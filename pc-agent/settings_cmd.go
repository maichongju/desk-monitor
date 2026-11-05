package main

import (
	"bytes"
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"os"
	"os/signal"
	"strings"

	"pcagent/internal/config"
	"pcagent/internal/link"
)

// connect links to the paired device for reading or changing settings. The device keeps one PC link at a time, so
// this takes the place of a running agent: stop that first, or it reconnects and the two keep replacing each other.
func connect(ctx context.Context, args []string, name string, errOut io.Writer) (*link.Control, []string, int) {
	fs, urlFlag, pathFlag := flags(name, errOut)
	if err := fs.Parse(args); err != nil {
		return nil, nil, 2
	}
	path, err := configPath(*pathFlag)
	if err != nil {
		fmt.Fprintln(errOut, "cannot find the config file:", err)
		return nil, nil, 1
	}
	saved, err := config.Load(path)
	if err != nil {
		fmt.Fprintln(errOut, err)
		return nil, nil, 1
	}
	url := firstNonEmpty(*urlFlag, saved.URL, defaultURL)
	if saved.Token == "" || saved.URL != url {
		fmt.Fprintln(errOut, "This PC is not paired with that device. On the device open Settings > PC > Pair a PC, then run pc-agent pair.")
		return nil, nil, 1
	}
	host, _ := os.Hostname()
	ctl, err := link.Dial(ctx, url, saved.Token, host)
	var de *link.DeviceError
	switch {
	case errors.As(err, &de) && de.Code == "auth":
		fmt.Fprintln(errOut, "The device does not accept the saved pairing (it was probably forgotten there). Pair again with pc-agent pair.")
		return nil, nil, 1
	case errors.Is(err, link.ErrNotPaired):
		fmt.Fprintln(errOut, err)
		return nil, nil, 1
	case err != nil:
		fmt.Fprintf(errOut, "Could not reach %s: %v\n", url, err)
		return nil, nil, 1
	}
	return ctl, fs.Args(), 0
}

func runSettings(args []string, out, errOut io.Writer) int {
	ctx, stop := signal.NotifyContext(context.Background(), os.Interrupt)
	defer stop()
	ctl, _, code := connect(ctx, args, "settings", errOut)
	if ctl == nil {
		return code
	}
	defer ctl.Close()
	printState(out, ctl.State(), nil)
	return 0
}

func runSet(args []string, out, errOut io.Writer) int {
	ctx, stop := signal.NotifyContext(context.Background(), os.Interrupt)
	defer stop()
	ctl, rest, code := connect(ctx, args, "set", errOut)
	if ctl == nil {
		return code
	}
	defer ctl.Close()

	patch, err := parseAssignments(rest)
	if err != nil {
		fmt.Fprintln(errOut, err)
		return 2
	}
	before := ctl.State()
	after, err := ctl.Patch(ctx, patch)
	var pe *link.PatchError
	if errors.As(err, &pe) {
		fmt.Fprintf(errOut, "The device refused the change and nothing was changed: %s", pe.Code)
		if len(pe.Keys) > 0 {
			fmt.Fprintf(errOut, " (%s)", strings.Join(pe.Keys, ", "))
		}
		fmt.Fprintln(errOut)
		return 1
	}
	if err != nil {
		fmt.Fprintln(errOut, "The change did not complete:", err)
		return 1
	}
	changed := map[string]bool{}
	for k := range patch {
		changed[k] = string(before.Settings[k]) != string(after.Settings[k])
	}
	printState(out, after, patch)
	for k, c := range changed {
		if !c {
			fmt.Fprintf(out, "%s was already that value.\n", k)
		}
	}
	return 0
}

// parseAssignments reads key=value pairs, each value JSON: a number, a list, an object.
func parseAssignments(args []string) (map[string]json.RawMessage, error) {
	if len(args) == 0 {
		return nil, errors.New("give at least one setting, for example: pc-agent set disp.bright=60")
	}
	patch := map[string]json.RawMessage{}
	for _, a := range args {
		k, v, ok := strings.Cut(a, "=")
		if !ok || k == "" {
			return nil, fmt.Errorf("%q is not key=value", a)
		}
		if !json.Valid([]byte(v)) {
			return nil, fmt.Errorf("the value of %s must be JSON (a number, a list like [\"AAPL\"], or an object), got %q", k, v)
		}
		if _, dup := patch[k]; dup {
			return nil, fmt.Errorf("%s is given twice", k)
		}
		patch[k] = json.RawMessage(v)
	}
	return patch, nil
}

// printState lists the settings, one per line with its range. When only is not nil, just those keys.
func printState(out io.Writer, st link.State, only map[string]json.RawMessage) {
	keys := st.Keys()
	width := 0
	for _, k := range keys {
		if only != nil && only[k] == nil {
			continue
		}
		width = max(width, len(k))
	}
	for _, k := range keys {
		if only != nil && only[k] == nil {
			continue
		}
		line := fmt.Sprintf("%-*s  %s", width, k, compact(st.Settings[k]))
		if l, ok := st.Limits[k]; ok && only == nil {
			line += fmt.Sprintf("   (%d to %d, default %d)", l.Min, l.Max, l.Def)
		}
		fmt.Fprintln(out, line)
	}
}

func compact(raw json.RawMessage) string {
	var b bytes.Buffer
	if err := json.Compact(&b, raw); err != nil {
		return string(raw)
	}
	return b.String()
}
