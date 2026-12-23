package link_test

import (
	"context"
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"os"
	"strings"
	"testing"
	"time"

	"github.com/coder/websocket"
	"github.com/santhosh-tekuri/jsonschema/v6"

	"pcagent/internal/link"
	"pcagent/internal/usage"
)

func usageSchema(t *testing.T) *jsonschema.Schema {
	t.Helper()
	f, err := os.Open(protocolDir + "usage.schema.json")
	if err != nil {
		t.Fatal(err)
	}
	defer f.Close()
	doc, err := jsonschema.UnmarshalJSON(f)
	if err != nil {
		t.Fatal(err)
	}
	c := jsonschema.NewCompiler()
	if err := c.AddResource("usage.schema.json", doc); err != nil {
		t.Fatal(err)
	}
	s, err := c.Compile("usage.schema.json")
	if err != nil {
		t.Fatal(err)
	}
	return s
}

func TestUsageSamples(t *testing.T) {
	s := usageSchema(t)
	for name, good := range map[string]bool{"usage.json": true, "usage-one.json": true, "usage-bad-values.json": false} {
		raw, err := os.ReadFile(protocolDir + "samples/" + name)
		if err != nil {
			t.Fatal(err)
		}
		if err := validate(s, raw); (err == nil) != good {
			t.Errorf("%s: %v", name, err)
		}
	}
}

type limits struct{ changed chan struct{} }

func (limits) Latest(now time.Time) (usage.Message, bool) {
	return usage.Message{T: "usage", Now: now.Unix(), Claude: &usage.Service{ReadAt: now.Unix(),
		Session: &usage.Window{UsedPct: 12, ResetsAt: now.Unix() + 3600}, Week: &usage.Window{UsedPct: 50}}}, true
}

func (l limits) Changed() <-chan struct{} { return l.changed }

// The limits go out after welcome and again when there is news.
func TestRunSendsUsage(t *testing.T) {
	got := make(chan []byte, 8)
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		c, err := websocket.Accept(w, r, nil)
		if err != nil {
			return
		}
		defer c.CloseNow()
		ctx := r.Context()
		if _, _, err := c.Read(ctx); err != nil {
			return
		}
		if c.Write(ctx, websocket.MessageText, []byte(`{"t":"welcome","proto":1,"interval_ms":0}`)) != nil {
			return
		}
		for {
			_, data, err := c.Read(ctx)
			if err != nil {
				return
			}
			got <- data
		}
	}))
	defer srv.Close()

	source := limits{changed: make(chan struct{}, 1)}
	ctx, cancel := context.WithTimeout(context.Background(), 5*time.Second)
	defer cancel()
	go func() {
		_ = link.Run(ctx, link.Config{URL: "ws" + strings.TrimPrefix(srv.URL, "http"), Source: fixed{}, Usage: source})
	}()

	s := usageSchema(t)
	for i := range 2 {
		select {
		case raw := <-got:
			var m struct{ T string }
			if json.Unmarshal(raw, &m) != nil || m.T != "usage" {
				t.Fatalf("got %s", raw)
			}
			if err := validate(s, raw); err != nil {
				t.Error(err)
			}
		case <-ctx.Done():
			t.Fatalf("message %d did not come", i+1)
		}
		if i == 0 {
			source.changed <- struct{}{}
		}
	}
}
