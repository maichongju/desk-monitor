// Package link speaks the PC link protocol (protocol/README.md) to the device over a WebSocket: hello, welcome, then a
// sys sample at the interval the device asks for, the AI usage limits when there are new ones, with ping/pong, and a reconnect when the link drops.
package link

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"sync/atomic"
	"time"

	"github.com/coder/websocket"

	"pcagent/internal/metrics"
	"pcagent/internal/usage"
)

const (
	Proto         = 1
	maxMessage    = 4096 // the protocol drops anything larger
	maxPCName     = 31
	pingAfter     = 10 * time.Second // silence from the device before the agent pings it
	deadAfter     = 15 * time.Second // silence before the link is given up
	handshakeWait = 5 * time.Second
)

// Config describes one device and what to send it.
type Config struct {
	URL    string         // ws://host:port/ws
	Agent  string         // version string for hello
	PC     string         // computer name for hello
	Token  string         // from pairing; empty sends telemetry only. A device that refuses it is told no more (see Run)
	Source metrics.Source // where samples come from
	Usage  UsageSource    // the Claude and Codex limits; nil sends none
	Logf   func(format string, args ...any)
	Linked func(on bool) // the link came up or was lost; may be nil

	MinBackoff, MaxBackoff time.Duration // wait between attempts: doubles from Min up to Max; defaults 1 s and 30 s
}

func (c *Config) defaults() {
	if c.Logf == nil {
		c.Logf = func(string, ...any) {}
	}
	if c.Linked == nil {
		c.Linked = func(bool) {}
	}
	if c.MinBackoff <= 0 {
		c.MinBackoff = time.Second
	}
	if c.MaxBackoff < c.MinBackoff {
		c.MaxBackoff = max(30*time.Second, c.MinBackoff)
	}
}

// UsageSource holds the latest `usage` message (usage.Poller).
type UsageSource interface {
	Latest(now time.Time) (usage.Message, bool) // false while there is nothing to say
	Changed() <-chan struct{}                   // receives when there is news
	// Refresh reads the named services again, without waiting; news follows.
	Refresh(ctx context.Context, claude, codex bool)
}

// Messages. Unknown fields are ignored on both sides.
type hello struct {
	T     string `json:"t"`
	Proto int    `json:"proto"`
	Agent string `json:"agent"`
	PC    string `json:"pc"`
	Token string `json:"token,omitempty"`
}

type pairMsg struct {
	T    string `json:"t"`
	Code string `json:"code"`
	PC   string `json:"pc"`
}

type incoming struct {
	T          string `json:"t"`
	Proto      int    `json:"proto"`
	IntervalMS *int64 `json:"interval_ms"`
	Access     string `json:"access"`
	Device     string `json:"device"`
	Token      string `json:"token"`
	Code       string `json:"code"`
	Msg        string `json:"msg"`
	Service    string `json:"service"` // of "refresh": "claude", "codex", or absent for both
}

// DeviceError is an error message from the device (protocol/README.md): Code is "auth", "pair", "proto" or "busy".
type DeviceError struct {
	Code, Msg string
}

func (e *DeviceError) Error() string {
	return fmt.Sprintf("device refused: %s (%s)", e.Msg, e.Code)
}

// Paired is what the device hands over when a pairing code is accepted.
type Paired struct {
	Token  string // keep it: it is shown only once
	Device string // the device's firmware version
}

// Pair redeems a pairing code shown on the device's screen (Settings, PC) and returns the new token. The device then
// closes the connection; the agent connects again with hello and the token.
func Pair(ctx context.Context, url, code, pc string) (Paired, error) {
	dialCtx, cancel := context.WithTimeout(ctx, handshakeWait)
	c, _, err := websocket.Dial(dialCtx, url, nil)
	cancel()
	if err != nil {
		return Paired{}, err
	}
	defer c.CloseNow()
	c.SetReadLimit(maxMessage)

	if err := writeJSON(ctx, c, pairMsg{T: "pair", Code: code, PC: truncate(pc, maxPCName)}); err != nil {
		return Paired{}, err
	}
	readCtx, cancel := context.WithTimeout(ctx, handshakeWait)
	defer cancel()
	m, err := readMsg(readCtx, c)
	if err != nil {
		return Paired{}, err
	}
	switch m.T {
	case "paired":
		if m.Token == "" {
			return Paired{}, errors.New("the device accepted the code but sent no token")
		}
		return Paired{Token: m.Token, Device: m.Device}, nil
	case "error":
		return Paired{}, &DeviceError{Code: m.Code, Msg: m.Msg}
	default:
		return Paired{}, fmt.Errorf("expected paired, got %q", m.T)
	}
}

type sysMsg struct {
	T   string `json:"t"`
	Seq int64  `json:"seq"`
	metrics.Sample
}

// Run keeps a link to the device until ctx ends, reconnecting after any failure. It always returns ctx's error.
func Run(ctx context.Context, cfg Config) error {
	cfg.defaults()
	delay := cfg.MinBackoff
	for {
		welcomed, err := session(ctx, &cfg)
		if ctx.Err() != nil {
			return ctx.Err()
		}
		// A token the device no longer knows (it was forgotten there): carry on with telemetry only instead of being
		// refused for ever, and say how to get the rest back. The saved token is left alone.
		var de *DeviceError
		if errors.As(err, &de) && de.Code == "auth" && cfg.Token != "" {
			cfg.Logf("the device does not accept the saved token (it was probably forgotten there); sending telemetry only. Pair again to get full access")
			cfg.Token = ""
			delay = cfg.MinBackoff
		}
		if welcomed {
			delay = cfg.MinBackoff // it worked for a while: start the waits again from the short one
		}
		cfg.Logf("link lost: %v; retry in %v", err, delay)
		select {
		case <-ctx.Done():
			return ctx.Err()
		case <-time.After(delay):
		}
		delay = min(delay*2, cfg.MaxBackoff)
	}
}

// session is one connection: dial, hello, welcome, then samples until something fails. welcomed says whether the
// device accepted the hello.
func session(ctx context.Context, cfg *Config) (welcomed bool, err error) {
	dialCtx, cancel := context.WithTimeout(ctx, handshakeWait)
	c, _, err := websocket.Dial(dialCtx, cfg.URL, nil)
	cancel()
	if err != nil {
		return false, err
	}
	defer c.CloseNow()
	c.SetReadLimit(maxMessage)

	if err := writeJSON(ctx, c, hello{T: "hello", Proto: Proto, Agent: cfg.Agent, PC: truncate(cfg.PC, maxPCName), Token: cfg.Token}); err != nil {
		return false, err
	}
	readCtx, cancel := context.WithTimeout(ctx, handshakeWait)
	first, err := readMsg(readCtx, c)
	cancel()
	if err != nil {
		return false, err
	}
	switch first.T {
	case "welcome":
	case "error":
		return false, &DeviceError{Code: first.Code, Msg: first.Msg}
	default:
		return false, fmt.Errorf("expected welcome, got %q", first.T)
	}
	interval := intervalOf(first)
	access := "telemetry only"
	if first.Access == "full" {
		access = "full access"
	}
	cfg.Logf("linked to %s, sample interval %d ms, %s", cfg.URL, interval.Milliseconds(), access)
	cfg.Linked(true)
	defer cfg.Linked(false)

	// From here a reader goroutine answers pings and watches for a new interval or an error; this function sends.
	// The reader outlives ctx on purpose: when the agent stops, Close below must finish the closing handshake, and a
	// cancelled read would cut the connection instead. It ends with the connection or when this function returns.
	readerCtx, stopReader := context.WithCancel(context.WithoutCancel(ctx))
	defer stopReader()
	var lastRx atomic.Int64
	lastRx.Store(time.Now().UnixNano())
	intervals := make(chan time.Duration, 1)
	failed := make(chan error, 1)
	go func() {
		for {
			m, err := readMsg(readerCtx, c)
			if err != nil {
				failed <- err
				return
			}
			lastRx.Store(time.Now().UnixNano())
			switch m.T {
			case "ping":
				if err := writeJSON(readerCtx, c, map[string]string{"t": "pong"}); err != nil {
					failed <- err
					return
				}
			case "refresh": // the owner tapped the refresh icon; the readings go on if this link drops
				if cfg.Usage != nil {
					all := m.Service == ""
					cfg.Usage.Refresh(ctx, all || m.Service == "claude", all || m.Service == "codex")
				}
			case "welcome": // a new interval at any time
				select {
				case <-intervals: // keep only the latest
				default:
				}
				intervals <- intervalOf(m)
			case "error":
				failed <- &DeviceError{Code: m.Code, Msg: m.Msg}
				return
			}
		}
	}()

	sample := time.NewTimer(0) // the first sample goes out right after welcome
	if interval == 0 {
		sample.Stop() // 0 means pause
	}
	housekeeping := time.NewTicker(time.Second)
	defer housekeeping.Stop()
	var seq int64
	var lastPing time.Time

	// The limits go out right after welcome, so a restarted device has them at once, and again after each reading.
	var news <-chan struct{}
	sendUsage := func() error {
		if cfg.Usage == nil {
			return nil
		}
		if msg, ok := cfg.Usage.Latest(time.Now()); ok {
			return writeJSON(ctx, c, msg)
		}
		return nil
	}
	if cfg.Usage != nil {
		news = cfg.Usage.Changed()
	}
	if err := sendUsage(); err != nil {
		return true, err
	}

	for {
		select {
		case <-ctx.Done():
			c.Close(websocket.StatusNormalClosure, "agent stopping")
			return true, ctx.Err()
		case err := <-failed:
			return true, err
		case iv := <-intervals:
			wasPaused := interval == 0
			interval = iv
			switch {
			case iv == 0:
				sample.Stop()
			case wasPaused:
				sample.Reset(0)
			default:
				sample.Reset(iv)
			}
		case <-news:
			if err := sendUsage(); err != nil {
				return true, err
			}
		case <-sample.C:
			msg := sysMsg{T: "sys", Seq: seq, Sample: cfg.Source.Sample()}
			if err := writeJSON(ctx, c, msg); err != nil {
				return true, err
			}
			seq++
			if interval > 0 {
				sample.Reset(interval)
			}
		case now := <-housekeeping.C:
			quiet := now.Sub(time.Unix(0, lastRx.Load()))
			if quiet > deadAfter {
				return true, errors.New("device went silent")
			}
			if quiet > pingAfter && now.Sub(lastPing) > pingAfter {
				lastPing = now
				if err := writeJSON(ctx, c, map[string]string{"t": "ping"}); err != nil {
					return true, err
				}
			}
		}
	}
}

func intervalOf(m incoming) time.Duration {
	if m.IntervalMS == nil || *m.IntervalMS < 0 {
		return time.Second // the protocol default
	}
	return time.Duration(*m.IntervalMS) * time.Millisecond
}

func writeJSON(ctx context.Context, c *websocket.Conn, v any) error {
	b, err := json.Marshal(v)
	if err != nil {
		return err
	}
	if len(b) > maxMessage {
		return fmt.Errorf("message of %d bytes is over the %d byte limit", len(b), maxMessage)
	}
	ctx, cancel := context.WithTimeout(ctx, handshakeWait)
	defer cancel()
	return c.Write(ctx, websocket.MessageText, b)
}

// readMsg waits for the next text message. A message that is not JSON is skipped like any unknown message.
func readMsg(ctx context.Context, c *websocket.Conn) (incoming, error) {
	for {
		typ, data, err := c.Read(ctx)
		if err != nil {
			return incoming{}, err
		}
		var m incoming
		if typ == websocket.MessageText && json.Unmarshal(data, &m) == nil && m.T != "" {
			return m, nil
		}
	}
}

func truncate(s string, n int) string {
	r := []rune(s)
	if len(r) > n {
		return string(r[:n])
	}
	return s
}
