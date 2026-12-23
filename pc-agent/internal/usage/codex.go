package usage

import (
	"bufio"
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"time"
)

const (
	codexTimeout = 30 * time.Second

	sessionMinutes = 300
	weekMinutes    = 7 * 24 * 60
)

// Codex reads the limits from the Codex installed on this PC, through its app server: started for one reading and ended
// again. Dir is the folder it runs in.
type Codex struct{ Dir string }

func (c Codex) Read(ctx context.Context) (Service, error) {
	ctx, cancel := context.WithTimeout(ctx, codexTimeout)
	defer cancel()
	cmd, err := command(ctx, c.Dir, "codex", "app-server")
	if err != nil {
		return Service{}, err
	}
	in, err := cmd.StdinPipe()
	if err != nil {
		return Service{}, err
	}
	out, err := cmd.StdoutPipe()
	if err != nil {
		return Service{}, err
	}
	if err := cmd.Start(); err != nil {
		return Service{}, err
	}
	s, readErr := askCodex(in, out, time.Now().Unix())
	_ = in.Close() // the app server ends when its input does
	_, _ = io.Copy(io.Discard, out)
	_ = cmd.Wait()
	return s, readErr
}

type rpcReply struct {
	ID     *int            `json:"id"`
	Result json.RawMessage `json:"result"`
	Error  *struct {
		Code int `json:"code"`
	} `json:"error"`
}

// askCodex speaks JSON-RPC, one message a line: initialize, initialized, then the rate limits.
func askCodex(in io.Writer, out io.Reader, readAt int64) (Service, error) {
	sc := bufio.NewScanner(out)
	sc.Buffer(make([]byte, 64*1024), 4<<20)
	send := func(line string) error {
		_, err := io.WriteString(in, line+"\n")
		return err
	}
	// reply waits for the answer to request `id`, past anything the server says on its own.
	reply := func(id int) (json.RawMessage, error) {
		for sc.Scan() {
			var r rpcReply
			if json.Unmarshal(sc.Bytes(), &r) != nil || r.ID == nil || *r.ID != id {
				continue
			}
			if r.Error != nil {
				return nil, fmt.Errorf("codex answered with error %d", r.Error.Code) // its words may name the account
			}
			return r.Result, nil
		}
		return nil, errors.New("codex ended without an answer")
	}
	if err := send(`{"method":"initialize","id":1,"params":{"clientInfo":{"name":"pc-agent","version":"1"}}}`); err != nil {
		return Service{}, err
	}
	if _, err := reply(1); err != nil {
		return Service{}, err
	}
	if err := send(`{"method":"initialized"}`); err != nil {
		return Service{}, err
	}
	if err := send(`{"method":"account/rateLimits/read","id":2}`); err != nil {
		return Service{}, err
	}
	result, err := reply(2)
	if err != nil {
		return Service{}, err
	}
	return parseCodex(result, readAt)
}

type codexWindow struct {
	UsedPercent *float64 `json:"usedPercent"`
	Minutes     int      `json:"windowDurationMins"`
	ResetsAt    *float64 `json:"resetsAt"`
}

// parseCodex takes each window by its length, not by whether it is called primary or secondary.
func parseCodex(result json.RawMessage, readAt int64) (Service, error) {
	var r struct {
		RateLimits struct {
			Primary   json.RawMessage `json:"primary"`
			Secondary json.RawMessage `json:"secondary"`
		} `json:"rateLimits"`
	}
	if json.Unmarshal(result, &r) != nil {
		return Service{}, ErrNoLimits
	}
	s := Service{ReadAt: readAt}
	for _, raw := range []json.RawMessage{r.RateLimits.Primary, r.RateLimits.Secondary} {
		var w codexWindow
		if json.Unmarshal(raw, &w) != nil {
			continue
		}
		var resets int64
		if w.ResetsAt != nil && *w.ResetsAt > 0 && *w.ResetsAt < maxTime {
			resets = int64(*w.ResetsAt)
		}
		switch w.Minutes {
		case sessionMinutes:
			s.Session = window(w.UsedPercent, resets)
		case weekMinutes:
			s.Week = window(w.UsedPercent, resets)
		}
	}
	if s.Session == nil && s.Week == nil {
		return Service{}, ErrNoLimits
	}
	return s, nil
}
