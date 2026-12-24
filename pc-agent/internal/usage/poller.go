package usage

import (
	"context"
	"errors"
	"os/exec"
	"sync"
	"time"
)

const (
	Every       = 5 * time.Minute  // between two readings
	notFreeWait = 3 * time.Hour    // after an answer that may have cost something
	keepAfter   = 2                // failed readings in a row for which the last good numbers are still sent
	minGap      = 30 * time.Second // between two readings of one tool, also when asked for one
)

// The services, in the order of the pollers' tables.
const (
	ClaudeService = iota
	CodexService
	services
)

// Reader asks one tool.
type Reader interface {
	Read(ctx context.Context) (Service, error)
}

type source struct {
	name   string
	reader Reader
	last   *Service // the last good reading
	failed int      // readings that failed since
	after  time.Time
	said   bool // the failure is in the log
	busy   bool // a reading is under way
	asked  time.Time
	wanted bool // the device waits for the reading under way
}

// free says whether the tool may be asked at `now`: not being asked, not just asked, and not in a wait.
func (s *source) free(now time.Time) bool {
	return !s.busy && !now.Before(s.after) && (s.asked.IsZero() || now.Sub(s.asked) >= minGap)
}

type status struct {
	reader StatusReader
	value  string
	at     time.Time // when it was last read
	failed int
	busy   bool
	asked  time.Time
}

// Poller asks both tools and both status pages now and then, on goroutines of its own, and holds what they said.
type Poller struct {
	Logf func(format string, args ...any)

	mu      sync.Mutex
	sources [services]source
	status  [services]status
	answers [services]bool // a refresh of this service is answered by the next message
	ready   bool           // there is something to send, also "nothing any more"
	changed chan struct{}
}

// NewPoller reads with the two readers; dir is where the real tools run.
func NewPoller(claude, codex Reader, logf func(string, ...any)) *Poller {
	return &Poller{
		Logf:    logf,
		sources: [services]source{{name: "Claude", reader: claude}, {name: "Codex", reader: codex}},
		changed: make(chan struct{}, 1),
	}
}

// WithStatus also reads the two status pages, with every reading and on a refresh. Call it before Run.
func (p *Poller) WithStatus(claude, codex StatusReader) *Poller {
	p.status[ClaudeService].reader, p.status[CodexService].reader = claude, codex
	return p
}

// Run reads until ctx ends.
func (p *Poller) Run(ctx context.Context) {
	t := time.NewTicker(Every)
	defer t.Stop()
	for {
		now := time.Now()
		p.readStatus(ctx, now) // on goroutines of its own: neither waits for the other
		p.ReadAll(ctx, now)
		select {
		case <-ctx.Done():
			return
		case <-t.C:
		}
	}
}

// ReadAll asks every tool that is due and then says that there is news.
func (p *Poller) ReadAll(ctx context.Context, now time.Time) {
	var wg sync.WaitGroup
	for i := range p.sources {
		if !p.start(i, now, false) {
			continue
		}
		wg.Go(func() { p.read(ctx, i, now) })
	}
	wg.Wait()
	if ctx.Err() == nil {
		p.signal()
	}
}

// Refresh reads the named services and both status pages at once, without waiting. A service that may not be asked
// now is answered with what is already known; one that is being read is answered when that reading ends.
func (p *Poller) Refresh(ctx context.Context, claude, codex bool) {
	p.refresh(ctx, time.Now(), [services]bool{claude, codex})
}

func (p *Poller) refresh(ctx context.Context, now time.Time, wanted [services]bool) {
	if wanted == ([services]bool{}) {
		return
	}
	answered := false
	for i := range p.sources {
		if !wanted[i] {
			continue
		}
		if p.start(i, now, true) {
			go func() { p.read(ctx, i, now) }()
			continue
		}
		p.mu.Lock()
		if !p.sources[i].busy {
			p.answers[i], answered = true, true
		}
		p.mu.Unlock()
	}
	p.readStatus(ctx, now)
	if answered {
		p.signal()
	}
}

// start marks source i busy when it may be read. With `wanted` the device waits, also for a reading already under way.
func (p *Poller) start(i int, now time.Time, wanted bool) bool {
	p.mu.Lock()
	defer p.mu.Unlock()
	s := &p.sources[i]
	s.wanted = s.wanted || wanted && s.busy
	if !s.free(now) {
		return false
	}
	s.busy, s.asked, s.wanted = true, now, wanted
	return true
}

func (p *Poller) read(ctx context.Context, i int, now time.Time) {
	s := &p.sources[i]
	got, err := s.reader.Read(ctx) // the reader never changes
	if ctx.Err() != nil {
		return
	}
	p.took(s, got, err, now)
	p.mu.Lock()
	s.busy = false
	answer := s.wanted
	s.wanted = false
	p.answers[i] = p.answers[i] || answer
	p.mu.Unlock()
	if answer {
		p.signal()
	}
}

// signal says that there is news, once anything was ever read.
func (p *Poller) signal() {
	p.mu.Lock()
	news := p.ready || p.sources[ClaudeService].last != nil || p.sources[CodexService].last != nil
	p.ready = news // nothing was ever read: nothing to say
	p.mu.Unlock()
	if news {
		select {
		case p.changed <- struct{}{}:
		default:
		}
	}
}

func (p *Poller) took(s *source, got Service, err error, now time.Time) {
	p.mu.Lock()
	defer p.mu.Unlock()
	if err == nil {
		if s.failed > 0 || s.last == nil {
			p.Logf("%s usage: read", s.name)
		}
		s.last, s.failed, s.said = &got, 0, false
		return
	}
	s.failed++
	if errors.Is(err, ErrNotFree) {
		s.after, s.last = now.Add(notFreeWait), nil
		p.Logf("%s usage: %v; not asked again for %v", s.name, err, notFreeWait)
		return
	}
	if s.failed > keepAfter || errors.Is(err, exec.ErrNotFound) {
		s.last = nil
	}
	if !s.said {
		s.said = true
		p.Logf("%s usage: %v", s.name, err)
	}
}

// readStatus asks the status pages that are not being asked and were not just asked.
func (p *Poller) readStatus(ctx context.Context, now time.Time) {
	for i := range p.status {
		s := &p.status[i]
		p.mu.Lock()
		due := s.reader != nil && !s.busy && (s.asked.IsZero() || now.Sub(s.asked) >= minGap)
		if due {
			s.busy, s.asked = true, now
		}
		p.mu.Unlock()
		if !due {
			continue
		}
		go func() {
			value, err := s.reader.Read(ctx)
			if ctx.Err() != nil {
				return
			}
			p.tookStatus(i, value, err, time.Now())
			p.signal()
		}()
	}
}

func (p *Poller) tookStatus(i int, value string, err error, now time.Time) {
	p.mu.Lock()
	defer p.mu.Unlock()
	s := &p.status[i]
	s.busy = false
	if err != nil {
		s.failed++
		if s.failed == statusGiveUp {
			s.value = StatusUnknown
			p.Logf("%s status: %v", p.sources[i].name, err)
		}
		return
	}
	s.value, s.at, s.failed = value, now, 0
}

// Latest is the message to send, stamped with `now`; false while there is nothing to say. It hands out the pending
// answers to a refresh, once.
func (p *Poller) Latest(now time.Time) (Message, bool) {
	p.mu.Lock()
	defer p.mu.Unlock()
	m := Message{T: "usage", Now: now.Unix(), Claude: p.sources[ClaudeService].last, Codex: p.sources[CodexService].last}
	if !p.ready {
		return m, false
	}
	var st Statuses
	for i, out := range []*string{&st.Claude, &st.Codex} {
		if s := p.status[i]; now.Sub(s.at) <= statusOld {
			*out = s.value
		}
	}
	if st != (Statuses{}) {
		m.Status = &st
	}
	for i, name := range []string{"claude", "codex"} {
		if p.answers[i] {
			m.Answers = append(m.Answers, name)
			p.answers[i] = false
		}
	}
	return m, true
}

// Changed receives when there is news.
func (p *Poller) Changed() <-chan struct{} { return p.changed }
