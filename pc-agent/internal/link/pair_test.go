package link_test

import (
	"context"
	"errors"
	"os"
	"strings"
	"testing"
	"time"

	"github.com/coder/websocket"

	"pcagent/internal/link"
)

// offer hands m to the test without ever blocking the fake device: an agent that reconnects more often than the test
// expects must not leave a device handler stuck, because the test server waits for its handlers when it closes.
func offer(ch chan msg, m msg) {
	select {
	case ch <- m:
	default:
	}
}

func TestPairReturnsTheToken(t *testing.T) {
	got := make(chan msg, 1)
	url := startDevice(t, func(p *peer) {
		got <- p.next(2 * time.Second)
		p.send(t, msg{"t": "paired", "token": "00112233445566778899aabbccddeeff", "device": "9.9"})
	})
	paired, err := link.Pair(context.Background(), url, "123456", "OFFICE")
	if err != nil {
		t.Fatal(err)
	}
	if paired.Token != "00112233445566778899aabbccddeeff" || paired.Device != "9.9" {
		t.Errorf("got %+v", paired)
	}
	m := <-got
	if m["t"] != "pair" || m["code"] != "123456" || m["pc"] != "OFFICE" {
		t.Errorf("the device was sent %v", m)
	}
}

func TestPairKeepsTheCodeAsText(t *testing.T) {
	got := make(chan msg, 1)
	url := startDevice(t, func(p *peer) {
		got <- p.next(2 * time.Second)
		p.send(t, msg{"t": "paired", "token": "x"})
	})
	if _, err := link.Pair(context.Background(), url, "000042", "PC"); err != nil {
		t.Fatal(err)
	}
	if m := <-got; m["code"] != "000042" { // a number would lose the zeros
		t.Errorf("code sent as %#v", m["code"])
	}
}

func TestPairWithAWrongCodeIsADeviceError(t *testing.T) {
	url := startDevice(t, func(p *peer) {
		p.next(2 * time.Second)
		p.send(t, msg{"t": "error", "code": "pair", "msg": "wrong code"})
	})
	_, err := link.Pair(context.Background(), url, "111111", "PC")
	var de *link.DeviceError
	if !errors.As(err, &de) || de.Code != "pair" || de.Msg != "wrong code" {
		t.Errorf("got %v, want a pair DeviceError", err)
	}
}

func TestPairNeedsAToken(t *testing.T) {
	url := startDevice(t, func(p *peer) {
		p.next(2 * time.Second)
		p.send(t, msg{"t": "paired", "device": "9.9"}) // accepted, but nothing to keep
	})
	if _, err := link.Pair(context.Background(), url, "123456", "PC"); err == nil {
		t.Error("a pairing without a token must be an error")
	}
}

// The shared samples in protocol/samples are what a device really sends: the agent must read them.
func TestAgentReadsTheProtocolSamples(t *testing.T) {
	paired, err := os.ReadFile(protocolDir + "samples/paired.json")
	if err != nil {
		t.Fatal(err)
	}
	errPair, _ := os.ReadFile(protocolDir + "samples/error-pair.json")
	reply := paired
	url := startDevice(t, func(p *peer) {
		p.next(2 * time.Second)
		_ = p.c.Write(context.Background(), websocket.MessageText, reply)
	})
	got, err := link.Pair(context.Background(), url, "040896", "DESKTOP")
	if err != nil || got.Token != "00112233445566778899aabbccddeeff" || got.Device != "0.1.0" {
		t.Errorf("paired.json: got %+v, %v", got, err)
	}
	reply = errPair
	var de *link.DeviceError
	if _, err := link.Pair(context.Background(), url, "040896", "DESKTOP"); !errors.As(err, &de) || de.Code != "pair" {
		t.Errorf("error-pair.json: got %v", err)
	}
}

func TestPairCutsALongComputerName(t *testing.T) {
	got := make(chan msg, 1)
	url := startDevice(t, func(p *peer) {
		got <- p.next(2 * time.Second)
		p.send(t, msg{"t": "paired", "token": "x"})
	})
	if _, err := link.Pair(context.Background(), url, "123456", strings.Repeat("n", 80)); err != nil {
		t.Fatal(err)
	}
	if m := <-got; len(m["pc"].(string)) != 31 {
		t.Errorf("pc name is %d chars, want 31", len(m["pc"].(string)))
	}
}

func TestPairWithNoDeviceFails(t *testing.T) {
	ctx, cancel := context.WithTimeout(context.Background(), 3*time.Second)
	defer cancel()
	if _, err := link.Pair(ctx, "ws://127.0.0.1:1/ws", "123456", "PC"); err == nil {
		t.Error("expected an error")
	}
}

func TestHelloCarriesTheTokenAndNothingElseChanges(t *testing.T) {
	result := make(chan msg, 1)
	url := startDevice(t, func(p *peer) {
		offer(result, p.next(2*time.Second))
		p.send(t, msg{"t": "welcome", "proto": 1, "interval_ms": 30, "access": "full"})
		p.nextOfType("sys", 2*time.Second)
	})
	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	go link.Run(ctx, link.Config{URL: url, Agent: "a", PC: "BOX", Token: "00112233445566778899aabbccddeeff", Source: fixed{}})
	h := <-result
	if h["token"] != "00112233445566778899aabbccddeeff" || h["t"] != "hello" || h["pc"] != "BOX" {
		t.Errorf("hello was %v", h)
	}
}

func TestHelloWithoutATokenHasNoTokenField(t *testing.T) {
	result := make(chan msg, 1)
	url := startDevice(t, func(p *peer) {
		offer(result, p.next(2*time.Second))
		p.send(t, welcome(0))
		p.next(time.Second)
	})
	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	go link.Run(ctx, link.Config{URL: url, Agent: "a", PC: "BOX", Source: fixed{}})
	if h := <-result; h["token"] != nil {
		t.Errorf("hello carries a token field: %v", h)
	}
}

// A device that forgot this PC refuses the old token; the agent must keep sending numbers without it, and tell the user.
func TestRefusedTokenFallsBackToTelemetry(t *testing.T) {
	first := make(chan msg, 1)
	second := make(chan msg, 1)
	logs := make(chan string, 64) // written by the agent's goroutine, read here
	url := startDevice(t, func(p *peer) {
		h := p.next(2 * time.Second)
		if p.n == 1 {
			offer(first, h)
			p.send(t, msg{"t": "error", "code": "auth", "msg": "wrong token"})
			return
		}
		offer(second, h)
		p.send(t, welcome(0))
		p.next(time.Second)
	})
	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	go link.Run(ctx, link.Config{
		URL: url, Agent: "a", PC: "BOX", Token: "stale", Source: fixed{},
		MinBackoff: 10 * time.Millisecond, MaxBackoff: 20 * time.Millisecond,
		Logf: func(f string, a ...any) {
			select {
			case logs <- f:
			default:
			}
		},
	})
	if h := <-first; h["token"] != "stale" {
		t.Errorf("the first hello should carry the token: %v", h)
	}
	select {
	case h := <-second:
		if h["token"] != nil {
			t.Errorf("after the refusal the agent should send no token: %v", h)
		}
	case <-time.After(3 * time.Second):
		t.Fatal("the agent did not reconnect")
	}
	told := false
	for len(logs) > 0 {
		if strings.Contains(<-logs, "Pair again") { // read every line: `told ||` would stop reading once true
			told = true
		}
	}
	if !told {
		t.Error("the user was not told to pair again")
	}
}

// Any other refusal (busy, proto) keeps the token: it is not the token's fault.
func TestOtherRefusalsKeepTheToken(t *testing.T) {
	second := make(chan msg, 1)
	url := startDevice(t, func(p *peer) {
		h := p.next(2 * time.Second)
		if p.n == 1 {
			p.send(t, msg{"t": "error", "code": "busy", "msg": "another agent"})
			return
		}
		offer(second, h)
		p.nextOfType("never", time.Second)
	})
	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	go link.Run(ctx, link.Config{
		URL: url, Agent: "a", PC: "BOX", Token: "keep", Source: fixed{},
		MinBackoff: 10 * time.Millisecond, MaxBackoff: 20 * time.Millisecond,
	})
	select {
	case h := <-second:
		if h["token"] != "keep" {
			t.Errorf("token lost after a busy refusal: %v", h)
		}
	case <-time.After(3 * time.Second):
		t.Fatal("the agent did not reconnect")
	}
}
