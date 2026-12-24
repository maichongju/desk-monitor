package usage

import (
	"context"
	"encoding/json"
	"errors"
	"io"
	"os/exec"
	"strings"
	"testing"
	"time"
)

// Recorded shapes with made up numbers and no ids.
const (
	claudeInit   = `{"type":"system","subtype":"init","tools":[]}` + "\n"
	claudeResult = `{"type":"result","subtype":"success","total_cost_usd":0,"duration_api_ms":0}` + "\n"
	claudeReport = `{"type":"assistant","usage_report":{"rate_limits":{"limits":[` +
		`{"kind":"session","percent":12,"resets_at":"2027-01-15T10:00:00-05:00"},` +
		`{"kind":"weekly_all","percent":50,"resets_at":null},` +
		`{"kind":"weekly_opus","percent":99}]}}}` + "\n"
)

func TestClaude(t *testing.T) {
	s, err := parseClaude(strings.NewReader(claudeInit+claudeReport+claudeResult), 1000)
	if err != nil {
		t.Fatal(err)
	}
	want := time.Date(2027, 1, 15, 15, 0, 0, 0, time.UTC).Unix()
	if s.ReadAt != 1000 || *s.Session != (Window{12, want}) || *s.Week != (Window{50, 0}) {
		t.Errorf("got %+v %+v %+v", s, s.Session, s.Week)
	}
}

func TestClaudeBrokenAndChanged(t *testing.T) {
	report := func(limits string) string {
		return `{"type":"assistant","usage_report":{"rate_limits":{"limits":` + limits + `}}}` + "\n"
	}
	result := func(cost, api string) string {
		return `{"type":"result","total_cost_usd":` + cost + `,"duration_api_ms":` + api + `}` + "\n"
	}
	notFree := map[string]string{
		"nothing":             "",
		"not JSON":            "Error: unknown option\n",
		"no result":           claudeReport,
		"a cost":              claudeReport + result("0.01", "0"),
		"API time":            claudeReport + result("0", "900"),
		"no cost field":       claudeReport + `{"type":"result","duration_api_ms":0}` + "\n",
		"answered by a model": `{"type":"assistant","message":{}}` + "\n" + result("0.02", "1200"),
		"no usage report":     claudeInit + claudeResult,
	}
	for name, stream := range notFree {
		if _, err := parseClaude(strings.NewReader(stream), 1); !errors.Is(err, ErrNotFree) {
			t.Errorf("%s: %v", name, err)
		}
	}
	noLimits := []string{`[]`, `null`, `[{"kind":"session"}]`, `[{"kind":"session","percent":"12"}]`, `[{"kind":"session","percent":-1}]`, `[7]`}
	for _, l := range noLimits {
		if _, err := parseClaude(strings.NewReader(report(l)+claudeResult), 1); !errors.Is(err, ErrNoLimits) {
			t.Errorf("%s: %v", l, err)
		}
	}
	// One window missing, a reset that is no date, more than all used.
	s, err := parseClaude(strings.NewReader(report(`[{"kind":"weekly_all","percent":104,"resets_at":"soon"}]`)+claudeResult), 1)
	if err != nil || s.Session != nil || *s.Week != (Window{100, 0}) {
		t.Errorf("got %+v, %v", s, err)
	}
}

func codexResult(a, b string) json.RawMessage {
	return json.RawMessage(`{"accountId":"x","rateLimits":{"planType":"x","primary":` + a + `,"secondary":` + b + `}}`)
}

const (
	codexSession = `{"usedPercent":7,"windowDurationMins":300,"resetsAt":1800006000}`
	codexWeek    = `{"usedPercent":33,"windowDurationMins":10080,"resetsAt":1800400000}`
)

func TestCodex(t *testing.T) {
	// The windows are taken by their length, whichever place they are in.
	for _, r := range []json.RawMessage{codexResult(codexSession, codexWeek), codexResult(codexWeek, codexSession)} {
		s, err := parseCodex(r, 5)
		if err != nil || *s.Session != (Window{7, 1800006000}) || *s.Week != (Window{33, 1800400000}) {
			t.Errorf("got %+v, %v", s, err)
		}
	}
	s, err := parseCodex(codexResult(codexWeek, "null"), 5)
	if err != nil || s.Session != nil || s.Week == nil {
		t.Errorf("one window: %+v, %v", s, err)
	}
	for _, r := range []json.RawMessage{codexResult("null", "null"), []byte(`{}`), []byte(`[]`), []byte(`x`),
		codexResult(`{"usedPercent":7,"windowDurationMins":60}`, `{"windowDurationMins":300}`)} {
		if _, err := parseCodex(r, 5); !errors.Is(err, ErrNoLimits) {
			t.Errorf("%s: %v", r, err)
		}
	}
}

func TestAskCodex(t *testing.T) {
	ok := `{"id":1,"result":{}}` + "\n" + `{"method":"remoteControl/status/changed","params":{}}` + "\n" +
		"noise\n" + `{"id":2,"result":` + string(codexResult(codexSession, codexWeek)) + `}` + "\n"
	var sent strings.Builder
	if s, err := askCodex(&sent, strings.NewReader(ok), 5); err != nil || s.Week == nil {
		t.Errorf("got %+v, %v", s, err)
	}
	if n := strings.Count(sent.String(), "\n"); n != 3 {
		t.Errorf("sent %d lines", n)
	}
	for _, bad := range []string{"", `{"id":1,"result":{}}`, `{"id":1,"error":{"code":-32600,"message":"who@example"}}`,
		`{"id":1,"result":{}}` + "\n" + `{"id":2,"error":{"code":1,"message":"who@example"}}`} {
		_, err := askCodex(io.Discard, strings.NewReader(bad), 5)
		if err == nil || strings.Contains(err.Error(), "who@") {
			t.Errorf("%q: %v", bad, err)
		}
	}
}

type fake struct {
	s     Service
	err   error
	calls int
}

func (f *fake) Read(context.Context) (Service, error) {
	f.calls++
	return f.s, f.err
}

func TestPoller(t *testing.T) {
	good := Service{ReadAt: 10, Week: &Window{UsedPct: 1}}
	claude := &fake{s: good}
	codex := &fake{err: exec.ErrNotFound}
	p := NewPoller(claude, codex, func(string, ...any) {})
	now := time.Unix(1_800_000_000, 0)
	read := func() (Message, bool) {
		now = now.Add(Every)
		p.ReadAll(context.Background(), now)
		return p.Latest(now)
	}
	if _, ok := p.Latest(now); ok {
		t.Error("something to say before anything was read")
	}
	m, ok := read()
	if !ok || m.Claude == nil || m.Codex != nil || m.T != "usage" || m.Now != now.Unix() {
		t.Fatalf("got %+v %v", m, ok)
	}
	// A failure or two keeps the last numbers, then the service is left out.
	claude.err = errors.New("no network")
	for i := range keepAfter {
		if m, _ = read(); m.Claude == nil {
			t.Fatalf("gone after %d failures", i+1)
		}
	}
	if m, ok = read(); !ok || m.Claude != nil {
		t.Errorf("still there, or nothing said: %+v %v", m, ok)
	}
	// An answer that may have cost something: dropped at once and not asked for hours.
	claude.err = nil
	read()
	claude.err = ErrNotFree
	if m, _ = read(); m.Claude != nil {
		t.Error("kept after an answer that was not free")
	}
	calls := claude.calls
	claude.err = nil
	for range int(notFreeWait/Every) - 1 {
		read()
	}
	if claude.calls != calls {
		t.Errorf("asked %d times within the wait", claude.calls-calls)
	}
	if m, _ = read(); claude.calls != calls+1 || m.Claude == nil {
		t.Error("not asked again after the wait")
	}
}

func TestPollerWithoutTools(t *testing.T) {
	p := NewPoller(&fake{err: exec.ErrNotFound}, &fake{err: exec.ErrNotFound}, func(string, ...any) {})
	p.ReadAll(context.Background(), time.Now())
	if _, ok := p.Latest(time.Now()); ok {
		t.Error("a message with no tool installed")
	}
}
