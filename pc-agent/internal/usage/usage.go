// Package usage reads how much of the Claude and ChatGPT (Codex) limits has been used, by asking the tools installed on
// this PC, and whether the services work, from their public status pages. Of the accounts it only ever handles
// percentages and reset times: never a tool's login files, tokens, account or plan.
package usage

import (
	"errors"
	"math"
)

// Window is one limit: how much of it is used and when it starts again (Unix seconds, 0 = not known).
type Window struct {
	UsedPct  float64 `json:"used_pct"`
	ResetsAt int64   `json:"resets_at,omitempty"`
}

// Service holds the two limits of one service and when they were read. A limit the tool did not give is nil.
type Service struct {
	ReadAt  int64   `json:"read_at"`
	Session *Window `json:"session,omitempty"` // the 5-hour limit
	Week    *Window `json:"week,omitempty"`
}

// Statuses is what the two status pages say (StatusOK and so on); a service that is not known is left out.
type Statuses struct {
	Claude string `json:"claude,omitempty"`
	Codex  string `json:"codex,omitempty"`
}

// Message is the `usage` message of protocol/README.md. Now is this PC's clock when it is sent.
type Message struct {
	T       string    `json:"t"`
	Now     int64     `json:"now"`
	Claude  *Service  `json:"claude,omitempty"`
	Codex   *Service  `json:"codex,omitempty"`
	Status  *Statuses `json:"status,omitempty"`
	Answers []string  `json:"answers,omitempty"` // the services whose refresh this message answers
}

var (
	// ErrNotFree: the answer does not prove that asking cost nothing, so it is not asked again for hours.
	ErrNotFree = errors.New("the answer was not a free usage report")
	// ErrNoLimits: the tool answered, but with nothing that can be shown.
	ErrNoLimits = errors.New("the answer holds no limits")
)

// Times outside these are taken as not known (2020 to 2100).
const (
	minTime = 1_577_836_800
	maxTime = 4_102_444_800
)

// window checks one reading; nil when it is unusable. Above 100 percent is used up.
func window(pct *float64, resetsAt int64) *Window {
	if pct == nil || math.IsNaN(*pct) || *pct < 0 {
		return nil
	}
	if resetsAt < minTime || resetsAt > maxTime {
		resetsAt = 0
	}
	return &Window{UsedPct: math.Min(*pct, 100), ResetsAt: resetsAt}
}
