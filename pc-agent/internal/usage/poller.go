package usage

import (
	"context"
	"errors"
	"os/exec"
	"sync"
	"time"
)

const (
	Every       = 5 * time.Minute // between two readings
	notFreeWait = 3 * time.Hour   // after an answer that may have cost something
	keepAfter   = 2               // failed readings in a row for which the last good numbers are still sent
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
}

// Poller asks both tools now and then, on goroutines of its own, and holds what they said.
type Poller struct {
	Logf func(format string, args ...any)

	mu      sync.Mutex
	sources [2]source // Claude, Codex
	ready   bool      // there is something to send, also "nothing any more"
	changed chan struct{}
}

// NewPoller reads with the two readers; dir is where the real tools run.
func NewPoller(claude, codex Reader, logf func(string, ...any)) *Poller {
	return &Poller{
		Logf:    logf,
		sources: [2]source{{name: "Claude", reader: claude}, {name: "Codex", reader: codex}},
		changed: make(chan struct{}, 1),
	}
}

// Run reads until ctx ends.
func (p *Poller) Run(ctx context.Context) {
	t := time.NewTicker(Every)
	defer t.Stop()
	for {
		p.ReadAll(ctx, time.Now())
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
		s := &p.sources[i] // only this goroutine writes its reader and waiting time
		if now.Before(s.after) {
			continue
		}
		wg.Go(func() {
			got, err := s.reader.Read(ctx)
			if ctx.Err() == nil {
				p.took(s, got, err, now)
			}
		})
	}
	wg.Wait()
	if ctx.Err() != nil {
		return
	}
	p.mu.Lock()
	news := p.ready || p.sources[0].last != nil || p.sources[1].last != nil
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

// Latest is the message to send, stamped with `now`; false while there is nothing to say.
func (p *Poller) Latest(now time.Time) (Message, bool) {
	p.mu.Lock()
	defer p.mu.Unlock()
	return Message{T: "usage", Now: now.Unix(), Claude: p.sources[0].last, Codex: p.sources[1].last}, p.ready
}

// Changed receives after each round of readings.
func (p *Poller) Changed() <-chan struct{} { return p.changed }
