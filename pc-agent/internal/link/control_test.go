package link_test

import (
	"context"
	"encoding/json"
	"errors"
	"testing"
	"time"

	"pcagent/internal/link"
)

func settingsMsg(bright int) msg {
	return msg{
		"t": "settings", "proto": 1, "version": "9.9",
		"settings": msg{"disp.bright": bright, "st.list": []string{"AAPL"}, "u.temp": 0},
		"limits":   msg{"disp.bright": msg{"min": 5, "max": 100, "def": 80}, "u.temp": msg{"min": 0, "max": 2, "def": 0}, "st.list": msg{"max": 8}},
	}
}

// pairedDevice welcomes with the given access and, for "full", sends settings; then answers patches until closed.
func pairedDevice(t *testing.T, access string, stray bool) string {
	return startDevice(t, func(p *peer) {
		h := p.next(2 * time.Second)
		if h == nil || h["t"] != "hello" {
			return
		}
		if h["token"] == "stale" {
			p.send(t, msg{"t": "error", "code": "auth", "msg": "wrong token"})
			return
		}
		p.send(t, msg{"t": "welcome", "proto": 1, "interval_ms": 1000, "access": access})
		if access != "full" {
			p.next(time.Second)
			return
		}
		p.send(t, msg{"t": "ping"})
		p.send(t, settingsMsg(80))
		bright := 80
		for {
			m := p.next(3 * time.Second)
			if m == nil {
				return
			}
			switch m["t"] {
			case "get":
				p.send(t, settingsMsg(bright))
			case "patch":
				id := m["id"]
				body, _ := m["settings"].(map[string]any)
				if _, bad := body["nope"]; bad {
					p.send(t, msg{"t": "patched", "id": id, "ok": false, "error": "bad_value", "keys": []string{"nope"}})
					continue
				}
				if v, ok := body["disp.bright"].(float64); ok {
					bright = int(v)
				}
				if stray { // a change made on the device arrives between the question and the answer
					p.send(t, settingsMsg(bright+1))
				}
				p.send(t, msg{"t": "patched", "id": id, "ok": true})
				p.send(t, settingsMsg(bright))
			}
		}
	})
}

func ctx5(t *testing.T) context.Context {
	ctx, cancel := context.WithTimeout(context.Background(), 8*time.Second)
	t.Cleanup(cancel)
	return ctx
}

func TestDialReadsTheSettingsAndLimits(t *testing.T) {
	ctl, err := link.Dial(ctx5(t), pairedDevice(t, "full", false), "good", "PC")
	if err != nil {
		t.Fatal(err)
	}
	defer ctl.Close()
	st := ctl.State()
	if st.Version != "9.9" || string(st.Settings["disp.bright"]) != "80" || string(st.Settings["st.list"]) != `["AAPL"]` {
		t.Errorf("state %+v", st)
	}
	if l := st.Limits["disp.bright"]; l != (link.Limit{Min: 5, Max: 100, Def: 80}) {
		t.Errorf("limit %+v", l)
	}
	if _, has := st.Limits["st.list"]; has { // the list's limit has no min/max/def: it is not an integer key
		t.Error("st.list should have no integer limit")
	}
	if keys := st.Keys(); len(keys) != 3 || keys[0] != "disp.bright" || keys[2] != "u.temp" {
		t.Errorf("keys %v", keys)
	}
}

func TestPatchChangesAndReturnsTheNewState(t *testing.T) {
	ctl, err := link.Dial(ctx5(t), pairedDevice(t, "full", false), "good", "PC")
	if err != nil {
		t.Fatal(err)
	}
	defer ctl.Close()
	st, err := ctl.Patch(ctx5(t), map[string]json.RawMessage{"disp.bright": json.RawMessage("42")})
	if err != nil || string(st.Settings["disp.bright"]) != "42" {
		t.Errorf("got %v, %v", st.Settings, err)
	}
	st, err = ctl.Patch(ctx5(t), map[string]json.RawMessage{"disp.bright": json.RawMessage("43")}) // ids move on
	if err != nil || string(st.Settings["disp.bright"]) != "43" {
		t.Errorf("second patch: %v, %v", st.Settings, err)
	}
}

func TestPatchWithAStrayMessageInFlight(t *testing.T) {
	ctl, err := link.Dial(ctx5(t), pairedDevice(t, "full", true), "good", "PC")
	if err != nil {
		t.Fatal(err)
	}
	defer ctl.Close()
	st, err := ctl.Patch(ctx5(t), map[string]json.RawMessage{"disp.bright": json.RawMessage("50")})
	if err != nil || string(st.Settings["disp.bright"]) != "50" { // the final state wins over the stray one
		t.Errorf("got %v, %v", st.Settings, err)
	}
}

func TestRefusedPatchIsAPatchErrorAndKeepsTheState(t *testing.T) {
	ctl, err := link.Dial(ctx5(t), pairedDevice(t, "full", false), "good", "PC")
	if err != nil {
		t.Fatal(err)
	}
	defer ctl.Close()
	_, err = ctl.Patch(ctx5(t), map[string]json.RawMessage{"nope": json.RawMessage("1")})
	var pe *link.PatchError
	if !errors.As(err, &pe) || pe.Code != "bad_value" || len(pe.Keys) != 1 || pe.Keys[0] != "nope" {
		t.Fatalf("got %v", err)
	}
	if string(ctl.State().Settings["disp.bright"]) != "80" {
		t.Error("the state changed after a refusal")
	}
	if _, err := ctl.Refresh(ctx5(t)); err != nil { // and the link still works
		t.Error(err)
	}
}

func TestRefreshAsksAgain(t *testing.T) {
	ctl, err := link.Dial(ctx5(t), pairedDevice(t, "full", false), "good", "PC")
	if err != nil {
		t.Fatal(err)
	}
	defer ctl.Close()
	_, _ = ctl.Patch(ctx5(t), map[string]json.RawMessage{"disp.bright": json.RawMessage("61")})
	st, err := ctl.Refresh(ctx5(t))
	if err != nil || string(st.Settings["disp.bright"]) != "61" {
		t.Errorf("got %v, %v", st.Settings, err)
	}
}

func TestDialWithoutPairingFails(t *testing.T) {
	if _, err := link.Dial(ctx5(t), "ws://127.0.0.1:1/ws", "", "PC"); !errors.Is(err, link.ErrNotPaired) {
		t.Errorf("an empty token: got %v", err)
	}
	if _, err := link.Dial(ctx5(t), pairedDevice(t, "telemetry", false), "good", "PC"); !errors.Is(err, link.ErrNotPaired) {
		t.Errorf("telemetry access: got %v", err)
	}
	_, err := link.Dial(ctx5(t), pairedDevice(t, "full", false), "stale", "PC")
	var de *link.DeviceError
	if !errors.As(err, &de) || de.Code != "auth" {
		t.Errorf("a stale token: got %v", err)
	}
	if _, err := link.Dial(ctx5(t), "ws://127.0.0.1:1/ws", "good", "PC"); err == nil {
		t.Error("no device should be an error")
	}
}
