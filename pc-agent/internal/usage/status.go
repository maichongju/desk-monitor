package usage

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"net/http"
	"time"
)

// What a service's status page says about the parts that are used. The zero value is "not known" and is never sent.
const (
	StatusUnknown = ""
	StatusOK      = "ok"
	StatusProblem = "problem" // a part is not fully working (maintenance included)
	StatusDown    = "down"    // a part has a major outage
)

const (
	ClaudeStatusURL = "https://status.claude.com/api/v2/summary.json"
	CodexStatusURL  = "https://status.openai.com/api/v2/summary.json"

	statusTimeout = 10 * time.Second
	statusLimit   = 256 << 10 // bytes; the pages are under 10 KB
	statusGiveUp  = 3         // failed readings in a row after which the last answer is forgotten
	statusOld     = 20 * time.Minute
)

// The parts of each status page that count, by their names there: what the owner uses. A name that is missing from a
// page is skipped; a page with none of them says nothing.
var statusParts = [2]map[string]bool{
	{"claude.ai": true, "Claude Code": true, "Claude API (api.anthropic.com)": true},
	{"Conversations": true, "Login": true, "Responses": true, "Codex in ChatGPT Desktop": true, "Codex on Web": true,
		"Codex API": true, "CLI": true, "VS Code extension": true},
}

// StatusReader reads one service's status.
type StatusReader interface {
	Read(ctx context.Context) (string, error)
}

// StatusPage reads a public status page (no login). Only https addresses are asked, and redirects must stay on https.
type StatusPage struct {
	URL       string
	Parts     map[string]bool
	UserAgent string
	Client    *http.Client // nil: a plain one
}

// ClaudeStatus and CodexStatus are the two pages. userAgent names this program and nothing about the PC or its owner.
func ClaudeStatus(userAgent string) StatusPage {
	return StatusPage{URL: ClaudeStatusURL, Parts: statusParts[0], UserAgent: userAgent}
}

func CodexStatus(userAgent string) StatusPage {
	return StatusPage{URL: CodexStatusURL, Parts: statusParts[1], UserAgent: userAgent}
}

var errNotHTTPS = errors.New("the status address is not https")

func (p StatusPage) Read(ctx context.Context) (string, error) {
	ctx, cancel := context.WithTimeout(ctx, statusTimeout)
	defer cancel()
	req, err := http.NewRequestWithContext(ctx, http.MethodGet, p.URL, nil)
	if err != nil {
		return StatusUnknown, err
	}
	if req.URL.Scheme != "https" {
		return StatusUnknown, errNotHTTPS
	}
	req.Header.Set("User-Agent", p.UserAgent)
	req.Header.Set("Accept", "application/json")
	client := http.Client{}
	if p.Client != nil {
		client = *p.Client
	}
	client.CheckRedirect = func(r *http.Request, via []*http.Request) error {
		if r.URL.Scheme != "https" {
			return errNotHTTPS
		}
		if len(via) >= 3 {
			return errors.New("too many redirects")
		}
		return nil
	}
	res, err := client.Do(req)
	if err != nil {
		return StatusUnknown, err
	}
	defer res.Body.Close()
	if res.StatusCode != http.StatusOK {
		return StatusUnknown, fmt.Errorf("the status page answered %d", res.StatusCode)
	}
	body, err := io.ReadAll(io.LimitReader(res.Body, statusLimit+1))
	if err != nil {
		return StatusUnknown, err
	}
	if len(body) > statusLimit {
		return StatusUnknown, errors.New("the status page is too large")
	}
	return parseStatus(body, p.Parts)
}

// parseStatus takes the worst of the counted components. A name may be listed more than once.
func parseStatus(body []byte, parts map[string]bool) (string, error) {
	var page struct {
		Components []struct {
			Name   string `json:"name"`
			Status string `json:"status"`
		} `json:"components"`
	}
	if err := json.Unmarshal(body, &page); err != nil {
		return StatusUnknown, errors.New("the status page is not the expected JSON")
	}
	result := StatusUnknown
	for _, c := range page.Components {
		if !parts[c.Name] || c.Status == "" {
			continue
		}
		switch {
		case c.Status == "major_outage":
			return StatusDown, nil
		case c.Status != "operational":
			result = StatusProblem
		case result == StatusUnknown:
			result = StatusOK
		}
	}
	return result, nil
}
