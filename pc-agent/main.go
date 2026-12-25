// Command pc-agent sends this computer's CPU, memory, network and disk numbers to the desk dashboard, and how much of the
// Claude and ChatGPT (Codex) limits is used.
//
//	pc-agent [--url ws://host:8080/ws]          run the agent, with an icon beside the clock on Windows
//	pc-agent pair [--url ...] [--code 123456]   pair with the device (code from Settings > PC on its screen)
//	pc-agent unpair                             forget the saved pairing on this PC
//	pc-agent settings                           show the device's settings (needs a pairing)
//	pc-agent set key=value ...                  change device settings, all or nothing (needs a pairing)
//	pc-agent autostart on|off|status            start the agent when you log in to Windows, without a window
package main

import (
	"bufio"
	"context"
	"errors"
	"flag"
	"fmt"
	"io"
	"log"
	"os"
	"os/signal"
	"path/filepath"
	"strings"
	"syscall"

	"pcagent/internal/config"
	"pcagent/internal/link"
	"pcagent/internal/metrics"
	"pcagent/internal/tray"
	"pcagent/internal/usage"
)

const (
	version    = "0.2.1" // the same as VERSION at the top of the repository; a test compares them
	defaultURL = "ws://localhost:8080/ws"
)

func main() {
	os.Exit(run(os.Args[1:], os.Stdin, os.Stdout, os.Stderr))
}

func run(args []string, in io.Reader, out, errOut io.Writer) int {
	if len(args) == 0 && doubleClicked() { // no terminal to write in: go on without the window
		args = []string{"autostart", "launch"}
	}
	cmd := "run"
	if len(args) > 0 && !strings.HasPrefix(args[0], "-") {
		cmd, args = args[0], args[1:]
	}
	switch cmd {
	case "run":
		return runAgent(args, errOut)
	case "pair":
		return runPair(args, in, out, errOut)
	case "unpair":
		return runUnpair(args, out, errOut)
	case "settings":
		return runSettings(args, out, errOut)
	case "set":
		return runSet(args, out, errOut)
	case "autostart":
		return runAutostart(args, out, errOut)
	default:
		fmt.Fprintf(errOut, "unknown command %q; use run, pair, unpair, settings, set or autostart\n", cmd)
		return 2
	}
}

// flags adds the options every command shares.
func flags(name string, errOut io.Writer) (*flag.FlagSet, *string, *string) {
	fs := flag.NewFlagSet(name, flag.ContinueOnError)
	fs.SetOutput(errOut)
	url := fs.String("url", "", "WebSocket address of the device (default: the paired device, else "+defaultURL+")")
	path := fs.String("config", "", "where the pairing is kept (default: the user's configuration folder)")
	return fs, url, path
}

func configPath(override string) (string, error) {
	if override != "" {
		return override, nil
	}
	return config.DefaultPath()
}

func runAgent(args []string, errOut io.Writer) int {
	fs, urlFlag, pathFlag := flags("run", errOut)
	noUsage := fs.Bool("no-usage", false, "do not ask Claude Code and Codex for their limits, nor their status pages")
	if err := fs.Parse(args); err != nil {
		return 2
	}
	path, err := configPath(*pathFlag)
	if err != nil {
		fmt.Fprintln(errOut, "cannot find a place for the config file:", err)
		return 1
	}
	saved, err := config.Load(path)
	if err != nil {
		fmt.Fprintln(errOut, err)
		return 1
	}
	url := firstNonEmpty(*urlFlag, saved.URL, defaultURL)
	token := ""
	if saved.Token != "" && saved.URL == url { // a token belongs to the device that issued it
		token = saved.Token
	}

	free, only := onlyOne(url)
	if !only {
		fmt.Fprintln(errOut, "pc-agent is already running for this display; its icon is beside the clock")
		return 1
	}
	defer free()

	ctx, stop := signal.NotifyContext(context.Background(), os.Interrupt, syscall.SIGTERM) // SIGTERM: the terminal was closed
	defer stop()
	icon := tray.Start(tray.Actions{Autostart: startsAtLogin, SetAutostart: setAutostart, Quit: stop, Logf: log.Printf})
	defer icon.Stop()
	name, _ := os.Hostname()
	log.Printf("pc-agent %s sending to %s", version, url)
	if saved.Token != "" && token == "" {
		log.Printf("the saved pairing is for %s, not this address; sending telemetry only", saved.URL)
	}
	var limits link.UsageSource
	// The tools run in a folder of their own, so that nothing of a project is picked up or left behind. It is in the user's
	// cache folder: in a shared temporary folder another user could make it first and put files there for the tools to read.
	if cache, cacheErr := os.UserCacheDir(); cacheErr != nil {
		log.Printf("AI usage is not read: %v", cacheErr)
	} else if !*noUsage {
		dir := filepath.Join(cache, "desk-monitor-pc-agent", "run")
		agent := "pc-agent/" + version + " (desk dashboard)"
		poller := usage.NewPoller(usage.Claude{Dir: dir}, usage.Codex{Dir: dir}, log.Printf).
			WithStatus(usage.ClaudeStatus(agent), usage.CodexStatus(agent))
		go poller.Run(ctx)
		limits = poller
	}
	err = link.Run(ctx, link.Config{
		Usage:  limits,
		URL:    url,
		Agent:  "pc-agent " + version,
		PC:     name,
		Token:  token,
		Source: metrics.NewSystem(),
		Logf:   log.Printf,
		Linked: icon.SetLinked,
	})
	if err != nil && !errors.Is(err, context.Canceled) {
		fmt.Fprintln(errOut, err)
		return 1
	}
	return 0
}

func runPair(args []string, in io.Reader, out, errOut io.Writer) int {
	fs, urlFlag, pathFlag := flags("pair", errOut)
	codeFlag := fs.String("code", "", "the 6-digit code on the device (asked for when left out)")
	if err := fs.Parse(args); err != nil {
		return 2
	}
	path, err := configPath(*pathFlag)
	if err != nil {
		fmt.Fprintln(errOut, "cannot find a place for the config file:", err)
		return 1
	}
	saved, err := config.Load(path)
	if err != nil {
		fmt.Fprintln(errOut, err)
		return 1
	}
	url := firstNonEmpty(*urlFlag, saved.URL, defaultURL)

	code := cleanCode(*codeFlag)
	if code == "" {
		fmt.Fprintf(out, "On the device open Settings > PC > Pair a PC, then type the code it shows.\nCode: ")
		line, _ := bufio.NewReader(in).ReadString('\n')
		code = cleanCode(line)
	}
	if len(code) != 6 {
		fmt.Fprintln(errOut, "the code is 6 digits")
		return 2
	}

	ctx, stop := signal.NotifyContext(context.Background(), os.Interrupt)
	defer stop()
	name, _ := os.Hostname()
	paired, err := link.Pair(ctx, url, code, name)
	var de *link.DeviceError
	switch {
	case errors.As(err, &de) && de.Code == "pair":
		fmt.Fprintf(errOut, "The device did not accept the code: %s.\nOpen Settings > PC > Pair a PC on the device for a new one.\n", de.Msg)
		return 1
	case err != nil:
		fmt.Fprintf(errOut, "Could not pair with %s: %v\n", url, err)
		return 1
	}
	if err := config.Save(path, config.File{URL: url, Token: paired.Token}); err != nil {
		fmt.Fprintln(errOut, "Paired, but the token could not be saved:", err)
		return 1
	}
	fmt.Fprintf(out, "Paired with %s (device version %s). Saved to %s.\nRun pc-agent to start sending.\n", url, paired.Device, path)
	return 0
}

func runUnpair(args []string, out, errOut io.Writer) int {
	fs, _, pathFlag := flags("unpair", errOut)
	if err := fs.Parse(args); err != nil {
		return 2
	}
	path, err := configPath(*pathFlag)
	if err != nil {
		fmt.Fprintln(errOut, "cannot find the config file:", err)
		return 1
	}
	saved, err := config.Load(path)
	if err != nil {
		fmt.Fprintln(errOut, err)
		return 1
	}
	if saved.Token == "" {
		fmt.Fprintln(out, "This PC is not paired.")
		return 0
	}
	if err := config.Save(path, config.File{URL: saved.URL}); err != nil {
		fmt.Fprintln(errOut, err)
		return 1
	}
	fmt.Fprintln(out, "Forgot the pairing on this PC. To remove it on the device too, use Forget in Settings > PC.")
	return 0
}

// cleanCode keeps the digits: people type "123 456" or "123-456".
func cleanCode(s string) string {
	var b strings.Builder
	for _, r := range s {
		if r >= '0' && r <= '9' {
			b.WriteRune(r)
		}
	}
	return b.String()
}

func firstNonEmpty(vals ...string) string {
	for _, v := range vals {
		if v != "" {
			return v
		}
	}
	return ""
}
