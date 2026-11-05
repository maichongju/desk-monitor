package link

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"sort"
	"time"

	"github.com/coder/websocket"
)

// ErrNotPaired means the device linked this agent as telemetry only, so it cannot read or change settings.
var ErrNotPaired = errors.New("this PC is not paired with the device (run pc-agent pair)")

// Limit is what the device says one integer setting accepts.
type Limit struct {
	Min, Max, Def int64
}

// State is the device's settings at one moment. Settings holds each value as the JSON the device sent: a number for the
// integer keys, an array for "st.list", an object for "loc.place" (absent while the device has no place saved).
type State struct {
	Version  string
	Settings map[string]json.RawMessage
	Limits   map[string]Limit
}

// Keys returns the setting names in order.
func (s State) Keys() []string {
	keys := make([]string, 0, len(s.Settings))
	for k := range s.Settings {
		keys = append(keys, k)
	}
	sort.Strings(keys)
	return keys
}

// PatchError is the device refusing a patch. Nothing was changed. Code is bad_value, bad_json, empty, not_paired or
// unsupported; Keys names the settings it did not accept.
type PatchError struct {
	Code string
	Keys []string
}

func (e *PatchError) Error() string {
	if len(e.Keys) > 0 {
		return fmt.Sprintf("the device refused the change: %s (%v)", e.Code, e.Keys)
	}
	return "the device refused the change: " + e.Code
}

// Control is a link used to read and change the device's settings. It needs a paired agent. The device keeps one PC
// link at a time, so it takes the place of a running agent (which would reconnect and take it back).
type Control struct {
	c      *websocket.Conn
	nextID int64
	state  State
}

const controlWait = 5 * time.Second

type rawSettings struct {
	Version  string                     `json:"version"`
	Settings map[string]json.RawMessage `json:"settings"`
	Limits   map[string]json.RawMessage `json:"limits"`
}

// Dial links to the device with the token and returns once the device has sent its settings.
func Dial(ctx context.Context, url, token, pc string) (*Control, error) {
	if token == "" {
		return nil, ErrNotPaired
	}
	dialCtx, cancel := context.WithTimeout(ctx, handshakeWait)
	c, _, err := websocket.Dial(dialCtx, url, nil)
	cancel()
	if err != nil {
		return nil, err
	}
	ctl := &Control{c: c}
	c.SetReadLimit(maxMessage)
	fail := func(err error) (*Control, error) { c.CloseNow(); return nil, err }

	if err := writeJSON(ctx, c, hello{T: "hello", Proto: Proto, Agent: "pc-agent control", PC: truncate(pc, maxPCName), Token: token}); err != nil {
		return fail(err)
	}
	m, _, err := ctl.read(ctx)
	if err != nil {
		return fail(err)
	}
	switch m.T {
	case "welcome":
		if m.Access != "full" {
			return fail(ErrNotPaired)
		}
	case "error":
		return fail(&DeviceError{Code: m.Code, Msg: m.Msg})
	default:
		return fail(fmt.Errorf("expected welcome, got %q", m.T))
	}
	if _, err := ctl.await(ctx, "settings", -1); err != nil {
		return fail(err)
	}
	return ctl, nil
}

// State is the last settings the device sent.
func (c *Control) State() State { return c.state }

// Close ends the link politely.
func (c *Control) Close() { _ = c.c.Close(websocket.StatusNormalClosure, "done") }

// Refresh asks the device for its settings again.
func (c *Control) Refresh(ctx context.Context) (State, error) {
	if err := writeJSON(ctx, c.c, map[string]string{"t": "get"}); err != nil {
		return State{}, err
	}
	if _, err := c.await(ctx, "settings", -1); err != nil {
		return State{}, err
	}
	return c.state, nil
}

// Patch changes settings; each value is JSON (a number, an array, an object). All or nothing: on a *PatchError nothing
// changed. On success it returns the settings as the device now has them.
func (c *Control) Patch(ctx context.Context, settings map[string]json.RawMessage) (State, error) {
	c.nextID++
	id := c.nextID
	if err := writeJSON(ctx, c.c, map[string]any{"t": "patch", "id": id, "settings": settings}); err != nil {
		return State{}, err
	}
	m, err := c.await(ctx, "patched", id)
	if err != nil {
		return State{}, err
	}
	if !m.OK {
		return State{}, &PatchError{Code: m.Error, Keys: m.Keys}
	}
	if _, err := c.await(ctx, "settings", -1); err != nil { // the new state follows the answer
		return State{}, err
	}
	return c.state, nil
}

// message is any message the control link reads.
type message struct {
	incoming
	OK    bool     `json:"ok"`
	Error string   `json:"error"`
	Keys  []string `json:"keys"`
	ID    *int64   `json:"id"`
}

func (c *Control) read(ctx context.Context) (message, []byte, error) {
	for {
		rctx, cancel := context.WithTimeout(ctx, controlWait)
		typ, data, err := c.c.Read(rctx)
		cancel()
		if err != nil {
			return message{}, nil, err
		}
		var m message
		if typ == websocket.MessageText && json.Unmarshal(data, &m) == nil && m.T != "" {
			return m, data, nil
		}
	}
}

// await reads until a message of type t arrives (and, for id >= 0, one that answers that patch), keeping the latest
// settings it passes and answering pings on the way.
func (c *Control) await(ctx context.Context, t string, id int64) (message, error) {
	for {
		m, raw, err := c.read(ctx)
		if err != nil {
			return message{}, err
		}
		switch m.T {
		case "ping":
			if err := writeJSON(ctx, c.c, map[string]string{"t": "pong"}); err != nil {
				return message{}, err
			}
		case "error":
			return message{}, &DeviceError{Code: m.Code, Msg: m.Msg}
		case "settings":
			if err := c.keep(raw); err != nil {
				return message{}, err
			}
			if t == "settings" {
				return m, nil
			}
		case "patched":
			if t == "patched" && (id < 0 || (m.ID != nil && *m.ID == id)) {
				return m, nil
			}
		}
	}
}

// keep stores a settings message.
func (c *Control) keep(raw []byte) error {
	var rs rawSettings
	if err := json.Unmarshal(raw, &rs); err != nil {
		return fmt.Errorf("the device sent settings that cannot be read: %w", err)
	}
	st := State{Version: rs.Version, Settings: rs.Settings, Limits: map[string]Limit{}}
	for k, v := range rs.Limits {
		var l struct{ Min, Max, Def *int64 }
		if json.Unmarshal(v, &l) == nil && l.Min != nil && l.Max != nil && l.Def != nil {
			st.Limits[k] = Limit{*l.Min, *l.Max, *l.Def}
		}
	}
	c.state = st
	return nil
}
