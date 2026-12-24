package usage

import (
	"bufio"
	"context"
	"encoding/json"
	"fmt"
	"io"
	"time"
)

// claudeArgs asks Claude Code for its own /usage screen as JSON. The other flags keep the call from saving a session and
// from running the user's hooks, plugins and MCP servers. Should "/usage" ever be taken as a question for a model, the
// cheapest one answers and it has no tools.
var claudeArgs = []string{
	"-p", "/usage", "--output-format", "stream-json", "--verbose",
	"--safe-mode", "--no-session-persistence", "--strict-mcp-config", "--no-chrome", "--model", "haiku", "--tools", "",
}

const claudeTimeout = 60 * time.Second

// Claude reads the limits from the Claude Code installed on this PC. Dir is the folder it runs in.
type Claude struct{ Dir string }

func (c Claude) Read(ctx context.Context) (Service, error) {
	ctx, cancel := context.WithTimeout(ctx, claudeTimeout)
	defer cancel()
	cmd, err := command(ctx, c.Dir, "claude", claudeArgs...)
	if err != nil {
		return Service{}, err
	}
	out, err := cmd.StdoutPipe()
	if err != nil {
		return Service{}, err
	}
	if err := cmd.Start(); err != nil {
		return Service{}, err
	}
	s, parseErr := parseClaude(out, time.Now().Unix())
	_, _ = io.Copy(io.Discard, out)
	if err := cmd.Wait(); err != nil && parseErr != nil {
		return Service{}, fmt.Errorf("%w (%v)", parseErr, err)
	}
	return s, parseErr
}

type claudeLine struct {
	Type   string `json:"type"`
	Report *struct {
		RateLimits *struct {
			Limits []json.RawMessage `json:"limits"`
		} `json:"rate_limits"`
	} `json:"usage_report"`
	CostUSD *float64 `json:"total_cost_usd"`
	APIms   *float64 `json:"duration_api_ms"`
}

type claudeLimit struct {
	Kind     string   `json:"kind"`
	Percent  *float64 `json:"percent"`
	ResetsAt *string  `json:"resets_at"`
}

// parseClaude reads the stream of one run. The report counts only when the run's result says that no model was asked.
// The report is marked as experimental, so anything missing or different leaves out that part.
func parseClaude(r io.Reader, readAt int64) (Service, error) {
	s := Service{ReadAt: readAt}
	reported, free := false, false
	sc := bufio.NewScanner(r)
	sc.Buffer(make([]byte, 64*1024), 4<<20)
	for sc.Scan() {
		var line claudeLine
		if json.Unmarshal(sc.Bytes(), &line) != nil {
			continue
		}
		if line.Report != nil {
			reported = true
			if line.Report.RateLimits != nil {
				for _, raw := range line.Report.RateLimits.Limits {
					s.add(raw)
				}
			}
		}
		if line.Type == "result" {
			free = line.CostUSD != nil && *line.CostUSD == 0 && line.APIms != nil && *line.APIms == 0
		}
	}
	switch {
	case !reported || !free:
		return Service{}, ErrNotFree
	case s.Session == nil && s.Week == nil:
		return Service{}, ErrNoLimits
	}
	return s, nil
}

func (s *Service) add(raw json.RawMessage) {
	var l claudeLimit
	if json.Unmarshal(raw, &l) != nil {
		return
	}
	var resets int64
	if l.ResetsAt != nil {
		if t, err := time.Parse(time.RFC3339, *l.ResetsAt); err == nil {
			resets = t.Unix()
		}
	}
	switch l.Kind {
	case "session":
		s.Session = window(l.Percent, resets)
	case "weekly_all":
		s.Week = window(l.Percent, resets)
	}
}
