package link_test

import (
	"bytes"
	"context"
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"os"
	"strings"
	"sync/atomic"
	"testing"
	"time"

	"github.com/coder/websocket"
	"github.com/santhosh-tekuri/jsonschema/v6"

	"pcagent/internal/link"
	"pcagent/internal/metrics"
)

const protocolDir = "../../../protocol/" // the repo's shared definition of the messages

// fixed is a Source that always reports the same machine.
type fixed struct{}

func (fixed) Sample() metrics.Sample {
	return metrics.Sample{
		CPU:   &metrics.CPU{Load: 42},
		RAM:   &metrics.RAM{UsedGB: 12.5, TotalGB: 32},
		Net:   &metrics.Net{Name: "Ethernet", DownBytes: 1e6, UpBytes: 2e5},
		Disks: []metrics.Disk{{ID: "C:", UsedPct: 62, TotalGB: 953}},
	}
}

func loadSchema(t *testing.T) *jsonschema.Schema {
	t.Helper()
	f, err := os.Open(protocolDir + "sys.schema.json")
	if err != nil {
		t.Fatal(err)
	}
	defer f.Close()
	doc, err := jsonschema.UnmarshalJSON(f)
	if err != nil {
		t.Fatal(err)
	}
	c := jsonschema.NewCompiler()
	if err := c.AddResource("sys.schema.json", doc); err != nil {
		t.Fatal(err)
	}
	s, err := c.Compile("sys.schema.json")
	if err != nil {
		t.Fatal(err)
	}
	return s
}

func validate(s *jsonschema.Schema, raw []byte) error {
	v, err := jsonschema.UnmarshalJSON(bytes.NewReader(raw))
	if err != nil {
		return err
	}
	return s.Validate(v)
}

// The schema harness itself: it must accept the good samples and reject the bad one, or the other tests prove nothing.
func TestSchemaHarness(t *testing.T) {
	s := loadSchema(t)
	for _, name := range []string{"sys-full.json", "sys-minimal.json", "sys-no-gpu.json"} {
		raw, err := os.ReadFile(protocolDir + "samples/" + name)
		if err != nil {
			t.Fatal(err)
		}
		if err := validate(s, raw); err != nil {
			t.Errorf("%s should be valid: %v", name, err)
		}
	}
	raw, _ := os.ReadFile(protocolDir + "samples/sys-bad-values.json")
	if validate(s, raw) == nil {
		t.Error("sys-bad-values.json should be invalid")
	}
}

// msg is a message from the agent, decoded loosely.
type msg map[string]any

// peer is the device side of one connection: a reader goroutine feeds in, so a test can wait with a timeout without
// cancelling a Read (which would close the connection).
type peer struct {
	c  *websocket.Conn
	in chan msg
	n  int // 1 for the first connection to the device
}

func (p *peer) send(t *testing.T, v any) {
	t.Helper()
	b, _ := json.Marshal(v)
	if err := p.c.Write(context.Background(), websocket.MessageText, b); err != nil {
		t.Errorf("device write: %v", err)
	}
}

// next returns the next message from the agent, or nil after wait.
func (p *peer) next(wait time.Duration) msg {
	select {
	case m := <-p.in:
		return m
	case <-time.After(wait):
		return nil
	}
}

// nextOfType skips other messages until one has type typ.
func (p *peer) nextOfType(typ string, wait time.Duration) msg {
	deadline := time.After(wait)
	for {
		select {
		case m := <-p.in:
			if m["t"] == typ {
				return m
			}
		case <-deadline:
			return nil
		}
	}
}

func TestSaysWhenTheLinkComesAndGoes(t *testing.T) {
	url := startDevice(t, func(p *peer) {
		p.next(2 * time.Second)
		if p.n == 1 {
			p.send(t, msg{"t": "error", "code": "busy", "msg": "not now"}) // refused: that is no link
			return
		}
		p.send(t, welcome(1000))
		if p.n > 2 {
			p.nextOfType("never", 5*time.Second)
		}
	})
	ctx, cancel := context.WithCancel(context.Background())
	said, done := make(chan bool, 16), make(chan struct{})
	go func() {
		defer close(done)
		_ = link.Run(ctx, link.Config{URL: url, Source: fixed{}, Logf: t.Logf, MinBackoff: time.Millisecond,
			Linked: func(on bool) { said <- on }})
	}()
	for i, want := range []bool{true, false, true} {
		select {
		case got := <-said:
			if got != want {
				t.Errorf("word %d: linked %v", i, got)
			}
		case <-time.After(3 * time.Second):
			t.Fatalf("word %d did not come", i)
		}
	}
	cancel()
	<-done
	if <-said {
		t.Error("still linked after the agent stopped")
	}
}

// startDevice runs a fake device; handle runs once per accepted connection. Returns its WebSocket address.
func startDevice(t *testing.T, handle func(p *peer)) string {
	t.Helper()
	var count atomic.Int32
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		c, err := websocket.Accept(w, r, nil)
		if err != nil {
			return
		}
		defer c.CloseNow()
		p := &peer{c: c, in: make(chan msg, 64), n: int(count.Add(1))}
		go func() {
			defer close(p.in)
			for {
				_, data, err := c.Read(context.Background())
				if err != nil {
					return
				}
				var m msg
				if json.Unmarshal(data, &m) == nil {
					p.in <- m
				}
			}
		}()
		handle(p)
	}))
	t.Cleanup(srv.Close)
	return "ws" + strings.TrimPrefix(srv.URL, "http") + "/ws"
}

// runAgent starts the agent against url and stops it when the test ends.
func runAgent(t *testing.T, url string, src metrics.Source) {
	t.Helper()
	ctx, cancel := context.WithCancel(context.Background())
	done := make(chan error, 1)
	go func() {
		done <- link.Run(ctx, link.Config{
			URL: url, Agent: "test-agent 1", PC: "TESTPC", Source: src,
			Logf: t.Logf, MinBackoff: 20 * time.Millisecond, MaxBackoff: 50 * time.Millisecond,
		})
	}()
	t.Cleanup(func() {
		cancel()
		select {
		case <-done:
		case <-time.After(5 * time.Second):
			t.Error("agent did not stop")
		}
	})
}

func welcome(interval int) msg {
	return msg{"t": "welcome", "proto": 1, "device": "test", "interval_ms": interval}
}

func TestHelloThenValidSamples(t *testing.T) {
	schema := loadSchema(t)
	result := make(chan []msg, 1)
	url := startDevice(t, func(p *peer) {
		h := p.next(2 * time.Second)
		p.send(t, welcome(30))
		var got []msg
		if h != nil {
			got = append(got, h)
		}
		for len(got) < 4 {
			m := p.nextOfType("sys", 2*time.Second)
			if m == nil {
				break
			}
			got = append(got, m)
		}
		result <- got
	})
	runAgent(t, url, fixed{})

	got := <-result
	if len(got) != 4 {
		t.Fatalf("got %d messages, want hello + 3 samples", len(got))
	}
	h := got[0]
	if h["t"] != "hello" || h["proto"] != float64(1) || h["agent"] != "test-agent 1" || h["pc"] != "TESTPC" {
		t.Errorf("bad hello: %v", h)
	}
	for i, m := range got[1:] {
		raw, _ := json.Marshal(m)
		if err := validate(schema, raw); err != nil {
			t.Errorf("sample %d is not valid against sys.schema.json: %v\n%s", i, err, raw)
		}
		if m["seq"] != float64(i) {
			t.Errorf("sample %d has seq %v", i, m["seq"])
		}
	}
}

func TestLongComputerNameIsCut(t *testing.T) {
	result := make(chan msg, 1)
	url := startDevice(t, func(p *peer) {
		offer(result, p.next(2*time.Second))
		p.send(t, welcome(0))
		p.next(time.Second)
	})
	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	go link.Run(ctx, link.Config{URL: url, Agent: "a", PC: strings.Repeat("x", 80), Source: fixed{}})
	if h := <-result; len(h["pc"].(string)) != 31 {
		t.Errorf("pc name is %d chars, want 31", len(h["pc"].(string)))
	}
}

func TestIntervalZeroPausesAndANewWelcomeResumes(t *testing.T) {
	result := make(chan [2]bool, 1)
	url := startDevice(t, func(p *peer) {
		p.next(2 * time.Second) // hello
		p.send(t, welcome(0))
		quiet := p.nextOfType("sys", 200*time.Millisecond) == nil
		p.send(t, welcome(20))
		resumed := p.nextOfType("sys", 2*time.Second) != nil
		result <- [2]bool{quiet, resumed}
	})
	runAgent(t, url, fixed{})
	r := <-result
	if !r[0] {
		t.Error("the agent sent a sample while paused")
	}
	if !r[1] {
		t.Error("the agent did not resume after a new welcome")
	}
}

func TestAnswersPing(t *testing.T) {
	result := make(chan bool, 1)
	url := startDevice(t, func(p *peer) {
		p.next(2 * time.Second)
		p.send(t, welcome(0))
		p.send(t, msg{"t": "ping"})
		result <- p.nextOfType("pong", 2*time.Second) != nil
	})
	runAgent(t, url, fixed{})
	if !<-result {
		t.Error("no pong")
	}
}

func TestReconnectsAfterTheDeviceDropsIt(t *testing.T) {
	second := make(chan struct{}, 1)
	url := startDevice(t, func(p *peer) {
		p.next(2 * time.Second)
		p.send(t, welcome(1000))
		if p.n == 1 {
			return // the device closes the first link
		}
		second <- struct{}{}
		p.nextOfType("never", time.Second)
	})
	runAgent(t, url, fixed{})
	select {
	case <-second:
	case <-time.After(3 * time.Second):
		t.Fatal("the agent did not reconnect")
	}
}

func TestRefusalStopsSamplesAndIsRetried(t *testing.T) {
	var samples atomic.Int32
	retried := make(chan struct{}, 1)
	url := startDevice(t, func(p *peer) {
		p.next(2 * time.Second) // hello
		if p.n == 1 {
			p.send(t, msg{"t": "error", "code": "busy", "msg": "another agent"})
			if p.nextOfType("sys", 200*time.Millisecond) != nil {
				samples.Add(1)
			}
			return
		}
		retried <- struct{}{}
		p.nextOfType("never", time.Second)
	})
	runAgent(t, url, fixed{})
	select {
	case <-retried:
	case <-time.After(3 * time.Second):
		t.Fatal("the agent did not try again after being refused")
	}
	if samples.Load() != 0 {
		t.Error("the agent sent samples after an error")
	}
}

func TestAgentRetriesWhileNoDeviceIsThere(t *testing.T) {
	// Nothing listens on the first address; the agent must keep trying and not crash or return.
	ctx, cancel := context.WithTimeout(context.Background(), 300*time.Millisecond)
	defer cancel()
	err := link.Run(ctx, link.Config{
		URL: "ws://127.0.0.1:1/ws", Source: fixed{}, MinBackoff: 10 * time.Millisecond, MaxBackoff: 20 * time.Millisecond,
	})
	if err != context.DeadlineExceeded {
		t.Errorf("Run returned %v, want the context's error", err)
	}
}

// The real source on this machine must produce something the schema accepts.
func TestRealSourceMatchesTheSchema(t *testing.T) {
	schema := loadSchema(t)
	src := metrics.NewSystem()
	time.Sleep(400 * time.Millisecond) // the CPU and network figures are measured over this span
	s := src.Sample()
	raw, _ := json.Marshal(struct {
		T string `json:"t"`
		metrics.Sample
	}{"sys", s})
	t.Logf("%s", raw)
	if err := validate(schema, raw); err != nil {
		t.Fatalf("real sample is invalid: %v\n%s", err, raw)
	}
	if s.CPU == nil || s.RAM == nil || len(s.Disks) == 0 {
		t.Errorf("expected cpu, ram and at least one disk on this machine: %s", raw)
	}
}
