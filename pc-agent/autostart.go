package main

import (
	"fmt"
	"io"
)

// setAutostart is the switch in the menu of the icon.
func setAutostart(on bool) error {
	if on {
		return autostartOn(io.Discard)
	}
	return autostartOff(io.Discard)
}

// runAutostart turns starting at login on or off for the current user, or shows it. "launch" is what the login entry
// runs: it starts the agent with no window and ends at once.
func runAutostart(args []string, out, errOut io.Writer) int {
	what := ""
	if len(args) == 1 {
		what = args[0]
	}
	var err error
	switch what {
	case "on":
		err = autostartOn(out)
	case "off":
		err = autostartOff(out)
	case "status":
		err = autostartStatus(out)
	case "launch":
		err = autostartLaunch()
	default:
		fmt.Fprintln(errOut, "use pc-agent autostart on, off or status")
		return 2
	}
	if err != nil {
		fmt.Fprintln(errOut, err)
		return 1
	}
	return 0
}
