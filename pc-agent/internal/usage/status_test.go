package usage

import (
	"context"
	"errors"
	"net/http"
	"net/http/httptest"
	"strings"
	"sync/atomic"
	"testing"
	"time"
)

func page(parts ...string) string {
	var list []string
	for i := 0; i+1 < len(parts); i += 2 {
		list = append(list, `{"name":"`+parts[i]+`","status":"`+parts[i+1]+`"}`)
	}
	return `{"page":{},"components":[` + strings.Join(list, ",") + `]}`
}

func TestParseStatus(t *testing.T) {
	claude, codex := statusParts[0], statusParts[1]
	for _, c := range []struct {
		parts map[string]bool
		body  string
		want  string
	}{
		{claude, page("claude.ai", "operational", "Claude Code", "operational", "Elsewhere", "major_outage"), StatusOK},
		{claude, page("claude.ai", "operational", "Claude Code", "degraded_performance"), StatusProblem},
		{claude, page("Claude API (api.anthropic.com)", "under_maintenance"), StatusProblem},
		{claude, page("claude.ai", "partial_outage", "Claude Code", "major_outage"), StatusDown},
		{claude, page("Claude Code", "major_outage", "claude.ai", "operational"), StatusDown},
		{codex, page("Login", "operational", "Login", "partial_outage", "CLI", "operational"), StatusProblem},
		{codex, page("Sora", "major_outage"), StatusUnknown},
		{codex, `{}`, StatusUnknown},
	} {
		if got, err := parseStatus([]byte(c.body), c.parts); err != nil || got != c.want {
			t.Errorf("%s: %q %v, want %q", c.body, got, err, c.want)
		}
	}
	if _, err := parseStatus([]byte("<html>"), claude); err == nil {
		t.Error("a page that is not JSON")
	}
}

func TestStatusPage(t *testing.T) {
	var agent atomic.Value
	srv := httptest.NewTLSServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		agent.Store(r.UserAgent())
		switch r.URL.Path {
		case "/big":
			_, _ = w.Write([]byte(strings.Repeat(" ", statusLimit+1)))
		case "/gone":
			http.Error(w, "no", http.StatusBadGateway)
		case "/plain":
			http.Redirect(w, r, "http://"+r.Host+"/", http.StatusFound)
		default:
			_, _ = w.Write([]byte(page("claude.ai", "operational")))
		}
	}))
	defer srv.Close()
	read := func(url string) (string, error) {
		p := ClaudeStatus("pc-agent/test (desk dashboard)")
		p.URL, p.Client = url, srv.Client()
		return p.Read(context.Background())
	}
	if got, err := read(srv.URL); err != nil || got != StatusOK {
		t.Errorf("got %q %v", got, err)
	}
	if agent.Load() != "pc-agent/test (desk dashboard)" {
		t.Errorf("user agent %q", agent.Load())
	}
	for _, path := range []string{"/big", "/gone", "/plain"} {
		if got, err := read(srv.URL + path); err == nil || got != StatusUnknown {
			t.Errorf("%s: %q %v", path, got, err)
		}
	}
	if _, err := read(strings.Replace(srv.URL, "https:", "http:", 1)); !errors.Is(err, errNotHTTPS) {
		t.Errorf("http asked: %v", err)
	}
}

// gate is a reader that answers when the test lets it.
type gate struct {
	calls, running atomic.Int32
	overlapped     atomic.Bool
	let            chan error
}

func (g *gate) Read(ctx context.Context) (Service, error) {
	g.calls.Add(1)
	if g.running.Add(1) > 1 {
		g.overlapped.Store(true)
	}
	defer g.running.Add(-1)
	select {
	case err := <-g.let:
		return Service{ReadAt: int64(g.calls.Load()), Week: &Window{UsedPct: 1}}, err
	case <-ctx.Done():
		return Service{}, ctx.Err()
	}
}

func news(t *testing.T, p *Poller) Message {
	t.Helper()
	select {
	case <-p.Changed():
	case <-time.After(2 * time.Second):
		t.Fatal("no news")
	}
	m, _ := p.Latest(time.Now())
	return m
}

func quiet(t *testing.T, p *Poller) {
	t.Helper()
	select {
	case <-p.Changed():
		t.Error("news nobody asked for")
	case <-time.After(30 * time.Millisecond):
	}
}

func TestRefreshLimits(t *testing.T) {
	ctx := context.Background()
	claude, codex := &gate{let: make(chan error, 8)}, &gate{let: make(chan error, 8)}
	p := NewPoller(claude, codex, func(string, ...any) {})
	now := time.Now()
	claude.let <- nil
	codex.let <- nil
	p.ReadAll(ctx, now)
	if m := news(t, p); m.Answers != nil {
		t.Errorf("answers %v", m.Answers)
	}

	// Within 30 seconds: answered at once, not read again.
	p.refresh(ctx, now.Add(minGap-time.Second), [services]bool{true, false})
	if m := news(t, p); len(m.Answers) != 1 || m.Answers[0] != "claude" || claude.calls.Load() != 1 {
		t.Errorf("got %v after %d calls", m.Answers, claude.calls.Load())
	}
	if m, _ := p.Latest(now); m.Answers != nil {
		t.Error("answered twice")
	}

	// Later: read, only the one asked for, and never twice at a time.
	later := now.Add(time.Minute)
	p.refresh(ctx, later, [services]bool{true, false})
	p.refresh(ctx, later.Add(time.Minute), [services]bool{true, false}) // still under way
	codex.let <- nil
	p.ReadAll(ctx, later.Add(time.Second)) // the timer finds it busy, and Codex free
	_ = news(t, p)                         // of the timer's round
	quiet(t, p)
	claude.let <- nil
	if m := news(t, p); len(m.Answers) != 1 || m.Claude.ReadAt != 2 {
		t.Errorf("got %+v", m)
	}
	if claude.calls.Load() != 2 || claude.overlapped.Load() {
		t.Errorf("%d calls, overlapped %v", claude.calls.Load(), claude.overlapped.Load())
	}

	// Both at once, one of which fails: both are answered, the old numbers stay.
	much := now.Add(time.Hour)
	claude.let <- errors.New("no network")
	codex.let <- nil
	p.refresh(ctx, much, [services]bool{true, true})
	answered := map[string]bool{}
	var m Message
	for len(answered) < 2 {
		m = news(t, p)
		for _, a := range m.Answers {
			answered[a] = true
		}
	}
	if m.Claude == nil || m.Claude.ReadAt != 2 {
		t.Errorf("got %+v", m.Claude)
	}
}

// An answer that was not free keeps a refresh away too.
func TestRefreshNotFree(t *testing.T) {
	claude := &fake{err: ErrNotFree}
	p := NewPoller(claude, &fake{s: Service{ReadAt: 1, Week: &Window{}}}, func(string, ...any) {})
	now := time.Now()
	p.ReadAll(context.Background(), now)
	_ = news(t, p)
	p.refresh(context.Background(), now.Add(notFreeWait-time.Minute), [services]bool{true, false})
	if m := news(t, p); len(m.Answers) != 1 || m.Claude != nil || claude.calls != 1 {
		t.Errorf("got %+v after %d calls", m, claude.calls)
	}
}

type fakeStatus struct {
	value atomic.Value // string
	err   atomic.Bool
	calls atomic.Int32
}

func (f *fakeStatus) Read(context.Context) (string, error) {
	f.calls.Add(1)
	if f.err.Load() {
		return StatusUnknown, errors.New("no network")
	}
	return f.value.Load().(string), nil
}

func TestPollerStatus(t *testing.T) {
	ctx := context.Background()
	a, b := &fakeStatus{}, &fakeStatus{}
	a.value.Store(StatusOK)
	b.value.Store(StatusDown)
	// Only Claude has numbers; both statuses still arrive.
	p := NewPoller(&fake{s: Service{ReadAt: 1, Week: &Window{}}}, &fake{err: errors.New("broken")}, func(string, ...any) {}).
		WithStatus(a, b)
	read := func(now time.Time) {
		p.readStatus(ctx, now)
		for {
			p.mu.Lock()
			busy := p.status[0].busy || p.status[1].busy
			p.mu.Unlock()
			if !busy {
				return
			}
			time.Sleep(time.Millisecond)
		}
	}
	now := time.Now()
	read(now)
	if _, ok := p.Latest(time.Now()); ok {
		t.Error("a status alone is sent before anything was read")
	}
	p.ReadAll(ctx, now)
	m, ok := p.Latest(time.Now())
	if !ok || m.Status == nil || *m.Status != (Statuses{StatusOK, StatusDown}) || m.Codex != nil {
		t.Fatalf("got %+v %+v", m, m.Status)
	}
	read(now.Add(time.Second)) // too soon
	if a.calls.Load() != 1 {
		t.Errorf("%d calls", a.calls.Load())
	}
	// Two failures keep the last word, the third forgets it.
	a.err.Store(true)
	for i := 1; i <= statusGiveUp; i++ {
		read(now.Add(time.Duration(i) * Every))
		m, _ = p.Latest(time.Now())
		if want := i < statusGiveUp; (m.Status.Claude == StatusOK) != want {
			t.Errorf("after %d failures: %q", i, m.Status.Claude)
		}
	}
	// An old word is not sent.
	if m, _ = p.Latest(time.Now().Add(statusOld + time.Minute)); m.Status != nil {
		t.Errorf("old status sent: %+v", m.Status)
	}
}
