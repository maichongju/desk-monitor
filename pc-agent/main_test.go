package main

import (
	"bytes"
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

// pairingDevice answers a `pair` message: the right code gets a token, anything else an error.
func pairingDevice(t *testing.T, goodCode string) string {
	t.Helper()
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		c, err := websocket.Accept(w, r, nil)
		if err != nil {
			return
		}
		defer c.CloseNow()
		ctx, cancel := context.WithTimeout(r.Context(), 5*time.Second)
		defer cancel()
		_, data, err := c.Read(ctx)
		if err != nil {
			return
		}
		var m map[string]any
		_ = json.Unmarshal(data, &m)
		reply := map[string]any{"t": "error", "code": "pair", "msg": "wrong code"}
		if m["t"] == "pair" && m["code"] == goodCode {
			reply = map[string]any{"t": "paired", "token": "00112233445566778899aabbccddeeff", "device": "9.9"}
		}
		b, _ := json.Marshal(reply)
		_ = c.Write(ctx, websocket.MessageText, b)
	}))
	t.Cleanup(srv.Close)
	return "ws" + strings.TrimPrefix(srv.URL, "http") + "/ws"
}

// cli runs the command line as a user would and returns its exit code and what it printed.
func cli(args []string, stdin string) (int, string, string) {
	var out, errOut bytes.Buffer
	code := run(args, strings.NewReader(stdin), &out, &errOut)
	return code, out.String(), errOut.String()
}

func TestPairSavesTheTokenForThatDevice(t *testing.T) {
	url := pairingDevice(t, "123456")
	cfg := filepath.Join(t.TempDir(), "agent.json")
	code, out, errOut := cli([]string{"pair", "--url", url, "--config", cfg, "--code", "123456"}, "")
	if code != 0 {
		t.Fatalf("exit %d: %s", code, errOut)
	}
	if !strings.Contains(out, "Paired") {
		t.Errorf("output: %q", out)
	}
	saved, _ := config.Load(cfg)
	if saved.URL != url || saved.Token != "00112233445566778899aabbccddeeff" {
		t.Errorf("saved %+v", saved)
	}
	if strings.Contains(out+errOut, saved.Token) {
		t.Error("the token must not be printed")
	}
}

func TestPairAsksForTheCodeAndAcceptsSpaces(t *testing.T) {
	url := pairingDevice(t, "040896")
	cfg := filepath.Join(t.TempDir(), "agent.json")
	code, out, errOut := cli([]string{"pair", "--url", url, "--config", cfg}, "040 896\n")
	if code != 0 {
		t.Fatalf("exit %d: %s", code, errOut)
	}
	if !strings.Contains(out, "Code:") {
		t.Errorf("it did not ask for the code: %q", out)
	}
	if saved, _ := config.Load(cfg); saved.Token == "" {
		t.Error("not saved")
	}
}

func TestWrongCodeSavesNothingAndSaysWhatToDo(t *testing.T) {
	url := pairingDevice(t, "123456")
	cfg := filepath.Join(t.TempDir(), "agent.json")
	code, _, errOut := cli([]string{"pair", "--url", url, "--config", cfg, "--code", "999999"}, "")
	if code != 1 || !strings.Contains(errOut, "wrong code") || !strings.Contains(errOut, "Pair a PC") {
		t.Errorf("exit %d, stderr %q", code, errOut)
	}
	if saved, _ := config.Load(cfg); saved.Token != "" {
		t.Error("a token was saved after a wrong code")
	}
}

func TestPairKeepsAnOldTokenWhenTheNewPairingFails(t *testing.T) {
	url := pairingDevice(t, "123456")
	cfg := filepath.Join(t.TempDir(), "agent.json")
	_ = config.Save(cfg, config.File{URL: url, Token: "old"})
	cli([]string{"pair", "--url", url, "--config", cfg, "--code", "000000"}, "")
	if saved, _ := config.Load(cfg); saved.Token != "old" {
		t.Errorf("old token lost: %+v", saved)
	}
}

func TestBadCodesAreRefusedBeforeTheNetwork(t *testing.T) {
	cfg := filepath.Join(t.TempDir(), "agent.json")
	for _, c := range []string{"12345", "1234567", "abcdef", ""} {
		code, _, errOut := cli([]string{"pair", "--url", "ws://127.0.0.1:1/ws", "--config", cfg, "--code", c}, "\n")
		if code != 2 || !strings.Contains(errOut, "6 digits") {
			t.Errorf("code %q: exit %d, stderr %q", c, code, errOut)
		}
	}
}

func TestPairWithNoDeviceReportsIt(t *testing.T) {
	cfg := filepath.Join(t.TempDir(), "agent.json")
	code, _, errOut := cli([]string{"pair", "--url", "ws://127.0.0.1:1/ws", "--config", cfg, "--code", "123456"}, "")
	if code != 1 || !strings.Contains(errOut, "Could not pair") {
		t.Errorf("exit %d, stderr %q", code, errOut)
	}
}

func TestUnpairForgetsTheTokenButKeepsTheAddress(t *testing.T) {
	cfg := filepath.Join(t.TempDir(), "agent.json")
	_ = config.Save(cfg, config.File{URL: "ws://box/ws", Token: "secret"})
	code, out, _ := cli([]string{"unpair", "--config", cfg}, "")
	if code != 0 || !strings.Contains(out, "Forgot") {
		t.Errorf("exit %d, out %q", code, out)
	}
	saved, _ := config.Load(cfg)
	if saved.Token != "" || saved.URL != "ws://box/ws" {
		t.Errorf("saved %+v", saved)
	}
	if _, out, _ := cli([]string{"unpair", "--config", cfg}, ""); !strings.Contains(out, "not paired") {
		t.Errorf("second unpair said %q", out)
	}
}

func TestUnknownCommandIsRefused(t *testing.T) {
	if code, _, errOut := cli([]string{"explode"}, ""); code != 2 || !strings.Contains(errOut, "unknown command") {
		t.Errorf("exit %d, stderr %q", code, errOut)
	}
}

func TestCleanCode(t *testing.T) {
	for in, want := range map[string]string{"123456": "123456", "123 456": "123456", "123-456\r\n": "123456", "abc": "", "": ""} {
		if got := cleanCode(in); got != want {
			t.Errorf("cleanCode(%q) = %q, want %q", in, got, want)
		}
	}
}
