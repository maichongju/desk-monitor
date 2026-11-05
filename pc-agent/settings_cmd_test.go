package main

import (
	"context"
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"path/filepath"
	"strings"
	"testing"
	"time"

	"github.com/coder/websocket"

	"pcagent/internal/config"
)

// settingsDevice is a device that knows one token. It keeps brightness and a list, and refuses unknown keys.
func settingsDevice(t *testing.T, goodToken string) string {
	t.Helper()
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		c, err := websocket.Accept(w, r, nil)
		if err != nil {
			return
		}
		defer c.CloseNow()
		ctx, cancel := context.WithTimeout(r.Context(), 6*time.Second)
		defer cancel()
		send := func(v any) {
			b, _ := json.Marshal(v)
			_ = c.Write(ctx, websocket.MessageText, b)
		}
		read := func() map[string]any {
			_, data, err := c.Read(ctx)
			if err != nil {
				return nil
			}
			var m map[string]any
			_ = json.Unmarshal(data, &m)
			return m
		}
		h := read()
		if h == nil || h["t"] != "hello" {
			return
		}
		if h["token"] != goodToken {
			send(map[string]any{"t": "error", "code": "auth", "msg": "wrong token"})
			return
		}
		bright, list := 80, `["AAPL","NVDA"]`
		state := func() map[string]any {
			return map[string]any{"t": "settings", "version": "9.9",
				"settings": map[string]any{"disp.bright": bright, "st.list": json.RawMessage(list)},
				"limits":   map[string]any{"disp.bright": map[string]int{"min": 5, "max": 100, "def": 80}, "st.list": map[string]int{"max": 8}}}
		}
		send(map[string]any{"t": "welcome", "proto": 1, "interval_ms": 1000, "access": "full"})
		send(state())
		for {
			m := read()
			if m == nil {
				return
			}
			if m["t"] != "patch" {
				continue
			}
			body, _ := m["settings"].(map[string]any)
			bad := []string{}
			for k, v := range body {
				switch k {
				case "disp.bright":
					if f, ok := v.(float64); !ok || f < 5 || f > 100 {
						bad = append(bad, k)
					}
				case "st.list":
				default:
					bad = append(bad, k)
				}
			}
			if len(bad) > 0 {
				send(map[string]any{"t": "patched", "id": m["id"], "ok": false, "error": "bad_value", "keys": bad})
				continue
			}
			if v, ok := body["disp.bright"].(float64); ok {
				bright = int(v)
			}
			if v, ok := body["st.list"]; ok {
				b, _ := json.Marshal(v)
				list = string(b)
			}
			send(map[string]any{"t": "patched", "id": m["id"], "ok": true})
			send(state())
		}
	}))
	t.Cleanup(srv.Close)
	return "ws" + strings.TrimPrefix(srv.URL, "http") + "/ws"
}

func pairedConfig(t *testing.T, url, token string) string {
	t.Helper()
	cfg := filepath.Join(t.TempDir(), "agent.json")
	if err := config.Save(cfg, config.File{URL: url, Token: token}); err != nil {
		t.Fatal(err)
	}
	return cfg
}

func TestSettingsListsEverythingWithItsRange(t *testing.T) {
	url := settingsDevice(t, "good")
	cfg := pairedConfig(t, url, "good")
	code, out, errOut := cli([]string{"settings", "--url", url, "--config", cfg}, "")
	if code != 0 {
		t.Fatalf("exit %d: %s", code, errOut)
	}
	for _, want := range []string{"disp.bright", "80", "(5 to 100, default 80)", `st.list`, `["AAPL","NVDA"]`} {
		if !strings.Contains(out, want) {
			t.Errorf("output lacks %q:\n%s", want, out)
		}
	}
	if strings.Contains(out, "good") {
		t.Error("the token must not be printed")
	}
}

func TestSetChangesAndShowsTheNewValue(t *testing.T) {
	url := settingsDevice(t, "good")
	cfg := pairedConfig(t, url, "good")
	code, out, errOut := cli([]string{"set", "--url", url, "--config", cfg, "disp.bright=42", `st.list=["RY.TO"]`}, "")
	if code != 0 {
		t.Fatalf("exit %d: %s", code, errOut)
	}
	if !strings.Contains(out, "disp.bright") || !strings.Contains(out, "42") || !strings.Contains(out, `["RY.TO"]`) {
		t.Errorf("output:\n%s", out)
	}
	if strings.Contains(out, "already") {
		t.Errorf("both values changed, but it says otherwise:\n%s", out)
	}
}

func TestSetSaysWhenNothingChanged(t *testing.T) {
	url := settingsDevice(t, "good")
	cfg := pairedConfig(t, url, "good")
	_, out, _ := cli([]string{"set", "--url", url, "--config", cfg, "disp.bright=80"}, "")
	if !strings.Contains(out, "disp.bright was already that value") {
		t.Errorf("output:\n%s", out)
	}
}

func TestSetRefusedChangesNothingAndNamesTheKeys(t *testing.T) {
	url := settingsDevice(t, "good")
	cfg := pairedConfig(t, url, "good")
	code, _, errOut := cli([]string{"set", "--url", url, "--config", cfg, "disp.bright=50", "nope=1"}, "")
	if code != 1 || !strings.Contains(errOut, "nothing was changed") || !strings.Contains(errOut, "bad_value") || !strings.Contains(errOut, "nope") {
		t.Errorf("exit %d, stderr %q", code, errOut)
	}
	// The fake keeps its state per connection, so "nothing changed" is checked where it can be: in the device test of the
	// real firmware code (test_pclink.c) and in the end-to-end run against the simulator.
}

func TestSetUsageMistakes(t *testing.T) {
	url := settingsDevice(t, "good")
	cfg := pairedConfig(t, url, "good")
	for _, args := range [][]string{
		{},                                 // nothing to set
		{"disp.bright"},                    // no value
		{"=5"},                             // no key
		{"disp.bright=abc"},                // not JSON
		{"disp.bright=1", "disp.bright=2"}, // twice
	} {
		full := append([]string{"set", "--url", url, "--config", cfg}, args...)
		if code, _, errOut := cli(full, ""); code != 2 || errOut == "" {
			t.Errorf("%v: exit %d, stderr %q", args, code, errOut)
		}
	}
}

func TestSettingsNeedAPairing(t *testing.T) {
	url := settingsDevice(t, "good")
	unpaired := filepath.Join(t.TempDir(), "agent.json")
	other := pairedConfig(t, "ws://somewhere.else/ws", "good") // a token for another device is not used here
	for name, cfg := range map[string]string{"never paired": unpaired, "paired elsewhere": other} {
		code, _, errOut := cli([]string{"settings", "--url", url, "--config", cfg}, "")
		if code != 1 || !strings.Contains(errOut, "not paired") {
			t.Errorf("%s: exit %d, stderr %q", name, code, errOut)
		}
	}
}

func TestStaleTokenSaysToPairAgain(t *testing.T) {
	url := settingsDevice(t, "good")
	cfg := pairedConfig(t, url, "stale")
	code, _, errOut := cli([]string{"set", "--url", url, "--config", cfg, "disp.bright=50"}, "")
	if code != 1 || !strings.Contains(errOut, "Pair again") {
		t.Errorf("exit %d, stderr %q", code, errOut)
	}
}

func TestSettingsWithNoDeviceReportsIt(t *testing.T) {
	cfg := pairedConfig(t, "ws://127.0.0.1:1/ws", "good")
	code, _, errOut := cli([]string{"settings", "--config", cfg}, "")
	if code != 1 || !strings.Contains(errOut, "Could not reach") {
		t.Errorf("exit %d, stderr %q", code, errOut)
	}
}
