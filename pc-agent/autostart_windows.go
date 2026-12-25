package main

import (
	"errors"
	"fmt"
	"io"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"syscall"

	"golang.org/x/sys/windows"
	"golang.org/x/sys/windows/registry"

	"pcagent/internal/config"
)

// The programs that Windows starts when this user logs in. Writing here needs no administrator. A test uses another key.
var runKey = `Software\Microsoft\Windows\CurrentVersion\Run`

const (
	runValue = "desk-monitor-pc-agent"
	logLimit = 1 << 20 // a log larger than this is started afresh at the next launch
)

func autostartOn(out io.Writer) error {
	exe, err := os.Executable()
	if err != nil {
		return err
	}
	k, _, err := registry.CreateKey(registry.CURRENT_USER, runKey, registry.SET_VALUE)
	if err != nil {
		return err
	}
	defer k.Close()
	if err := k.SetStringValue(runValue, launchCommand(exe)); err != nil {
		return err
	}
	fmt.Fprintf(out, "The agent now starts when you log in: %s\nKeep that file where it is. It was not started now.\n", exe)
	return nil
}

func autostartOff(out io.Writer) error {
	k, err := registry.OpenKey(registry.CURRENT_USER, runKey, registry.SET_VALUE)
	if err != nil {
		return err
	}
	defer k.Close()
	if err := k.DeleteValue(runValue); err != nil && !errors.Is(err, registry.ErrNotExist) {
		return err
	}
	fmt.Fprintln(out, "The agent no longer starts when you log in. One that is running now keeps running.")
	return nil
}

func launchCommand(exe string) string { return `"` + exe + `" autostart launch` }

// startsAtLogin says whether this very file starts at login. An entry for a file that was moved does not count, so turning
// the switch on puts it right.
func startsAtLogin() bool {
	exe, err := os.Executable()
	if err != nil {
		return false
	}
	k, err := registry.OpenKey(registry.CURRENT_USER, runKey, registry.QUERY_VALUE)
	if err != nil {
		return false
	}
	defer k.Close()
	command, _, err := k.GetStringValue(runValue)
	return err == nil && strings.EqualFold(command, launchCommand(exe))
}

func autostartStatus(out io.Writer) error {
	k, err := registry.OpenKey(registry.CURRENT_USER, runKey, registry.QUERY_VALUE)
	if err != nil {
		return err
	}
	defer k.Close()
	command, _, err := k.GetStringValue(runValue)
	switch {
	case errors.Is(err, registry.ErrNotExist):
		fmt.Fprintln(out, "Autostart is off.")
	case err != nil:
		return err
	default:
		fmt.Fprintf(out, "Autostart is on: %s\n", command)
	}
	return nil
}

// autostartLaunch starts `pc-agent run` with a console nobody sees, which the tools it runs inherit, and its log in a file
// beside the pairing.
func autostartLaunch() error {
	exe, err := os.Executable()
	if err != nil {
		return err
	}
	path, err := config.DefaultPath()
	if err != nil {
		return err
	}
	logPath := filepath.Join(filepath.Dir(path), "pc-agent.log")
	if err := os.MkdirAll(filepath.Dir(logPath), 0o700); err != nil {
		return err
	}
	mode := os.O_CREATE | os.O_WRONLY | os.O_APPEND
	if st, err := os.Stat(logPath); err == nil && st.Size() > logLimit {
		mode = os.O_CREATE | os.O_WRONLY | os.O_TRUNC
	}
	f, err := os.OpenFile(logPath, mode, 0o600)
	if err != nil {
		return err
	}
	defer f.Close()
	cmd := exec.Command(exe, "run")
	cmd.Stdout, cmd.Stderr = f, f
	cmd.SysProcAttr = &syscall.SysProcAttr{HideWindow: true, CreationFlags: windows.CREATE_NO_WINDOW}
	if err := cmd.Start(); err != nil {
		return err
	}
	return cmd.Process.Release()
}
