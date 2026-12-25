# PC agent

A small program that runs on your computer and sends its CPU, graphics card, memory, network and disk numbers to the desk dashboard, which shows them on the System page and the Home page. It also sends how much of your Claude and ChatGPT (Codex) limits is used, and whether the two services work.

Written in Go. It builds for Windows, Linux and macOS from the same code; Windows is the one that has been run. There it has an icon beside the clock.

## What it sends

| Block | Content |
| --- | --- |
| `cpu` | load in percent |
| `gpu` | name, load in percent, temperature, clock and memory of an NVIDIA card, from its driver (Windows only so far; with several cards, the one with the most memory) |
| `ram` | used and total, in GB (2^30 bytes, as Task Manager shows) |
| `net` | the main adapter (the one with the most traffic since boot) and its download and upload in bytes per second |
| `disks` | fixed drives only, sorted by id, at most 8 |

## AI usage limits

About every five minutes the agent asks the tools installed on this computer how much of their limits is used, and sends the percentages and reset times of the 5-hour and weekly limits, nothing else.

| Service | What the agent runs |
| --- | --- |
| Claude | `claude -p "/usage"` with JSON output, with no saved session, hooks, plugins or MCP servers. The question costs nothing: it is answered by Claude Code itself |
| ChatGPT | `codex app-server`, asked for `account/rateLimits/read`, then ended |

Both run in a folder of their own in your cache folder. The agent never reads the tools' login files or tokens, never asks the services about your account over the web itself, and never logs or sends account, e-mail or plan details.

A tool that is not installed or not signed in is left out. When a reading fails, the last good numbers are sent for two more tries. If an answer does not prove that asking was free (a cost, time spent at a model, or no usage report), Claude is not asked again for three hours. Claude Code marks this report as experimental, so a new version of it may need a new version of the agent. `--no-usage` turns all of this off.

**Status.** With each reading the agent also gets the two public status pages (`status.claude.com` and `status.openai.com`, `/api/v2/summary.json`, over https, without a login, naming only this program) and sends `ok`, `problem` or `down` for the parts used: claude.ai, Claude Code and the Claude API; ChatGPT's conversations, login, responses and the Codex parts. The names are in one table in `internal/usage/status.go`.

**Refresh.** A tap on the refresh icon on the device reads that service at once. A tool is asked at most once in 30 seconds, never twice at a time, and the three hour wait holds for taps too; a tap that meets a limit gets the numbers already known.

Anything the agent cannot read is left out of the message, never sent as 0. Not sent yet: CPU temperature, clock and power, graphics cards of other makers, ping. The exact message format is in [../protocol/README.md](../protocol/README.md).

## Build and run

You need [Go](https://go.dev/dl/) 1.27.3 or newer.

```bash
go build -o pc-agent
./pc-agent --url ws://localhost:8080/ws
```

That address is the simulator's. For the board, pair once (see Pairing below); after that `pc-agent` alone finds it, because pairing saves the address. To run without pairing use `--url ws://dashboard.local/ws`.

On Windows the file is `pc-agent.exe`. In a terminal it writes its log there; Ctrl+C stops it and closes the link cleanly. Opened with a double click it runs without a window. Only one agent runs per display: a second one says so and ends.

## The icon (Windows)

The agent shows an icon beside the clock, perhaps behind the arrow there: blue while the display is connected, grey while it is looked for. A click opens the menu: the connection, **Start with Windows** (the same switch as `autostart` below) and **Quit**.

The icon is drawn by `internal/icon` in the size Windows asks for. The picture of `pc-agent.exe` itself is in `rsrc_windows_amd64.syso`, which Go links by its name. After changing the drawing, make it again with `windres` from MSYS2:

```bash
go run ./internal/icon/mkico agent.ico
echo '1 ICON "agent.ico"' > agent.rc
windres -O coff agent.rc -o rsrc_windows_amd64.syso
```

| Command | What it does |
| --- | --- |
| `pc-agent` | runs the agent (the same as `pc-agent run`) |
| `pc-agent pair` | pairs this PC with the device, see below |
| `pc-agent unpair` | forgets the pairing on this PC |
| `pc-agent settings` | lists the device's settings with their ranges (needs a pairing) |
| `pc-agent set key=value ...` | changes device settings, all or nothing (needs a pairing) |
| `pc-agent autostart on`, `off`, `status` | starts the agent when you log in, see below |

| Option | Default | Meaning |
| --- | --- | --- |
| `--url` | the paired device, else `ws://localhost:8080/ws` | WebSocket address of the device |
| `--config` | `desk-monitor/pc-agent.json` in your user configuration folder | where the pairing is kept |
| `--code` | asked for | `pair` only: the 6-digit code from the device |
| `--no-usage` | off | `run` only: do not ask Claude Code and Codex for their limits, nor the status pages |

The sample interval is not an option: the device sets it in its `welcome` message, and can change it or pause the agent at any time.

If the device is not there or drops the link, the agent keeps trying, waiting 1 second at first and up to 30 seconds between attempts. A new connection replaces the old one on the device.

## Start at login (Windows)

```powershell
.\pc-agent.exe autostart on
.\pc-agent.exe autostart status
.\pc-agent.exe autostart off
```

`on` adds the program, where it is now, to the Run key of the current user; no administrator is needed. At the next login it starts without a window and writes its log to `pc-agent.log` beside the pairing (`%AppData%\desk-monitor`). `on` does not start it at once, and `off` does not stop one that is running (use Quit in its menu). Turn it off and on again after moving the file.

## Pairing

An unpaired agent can send its numbers to the System page and nothing more. Pairing gives it a token, which is what lets it do more later (change settings). You pair once per PC:

1. On the device open Settings > PC > Pair a PC. It shows a 6-digit code for two minutes.
2. Run the command the device shows, for example `pc-agent pair --url ws://dashboard.local/ws`, and type the code (spaces and dashes are fine), or give it with `--code 123456`. Without `--url` it looks for the simulator.
3. The agent saves the token. From then on `pc-agent` sends it automatically and the log says `full access`.

## Changing the device's settings

A paired agent can read and change every setting on the device except secrets (the Wi-Fi password, API keys). These are the same settings as the touch screen, and the device checks them the same way.

```bash
pc-agent settings                                   # every setting, with its range and default
pc-agent set disp.bright=60 u.temp=2                # numbers
pc-agent set 'st.list=["AAPL","RY.TO"]'             # the stocks watchlist
pc-agent set 'loc.place={"name":"Oslo","country":"Norway","country_code":"NO","lat":59.91,"lon":10.75}' loc.auto=0
```

A value is JSON. **All or nothing:** if any setting is unknown, out of range or not a whole number, the device says which and changes nothing. A name that looks like a secret is simply an unknown setting. The names and ranges come from the device, so `pc-agent settings` is always right for the firmware you have.

The device keeps one PC link, so these two commands connect in place of a running agent. Stop the agent first, or it reconnects and the two keep replacing each other. A settings screen inside the running agent is the planned way around that.

## More about pairing

Three wrong codes close the window on the device; open a new one. Pairing another PC replaces the first. To remove a pairing use Forget in Settings > PC on the device (the agent then says it is sending telemetry only and to pair again) and `pc-agent unpair` on the PC.

The token is saved in the config file in your user configuration folder (`%AppData%` on Windows, `~/.config` on Linux, `~/Library/Application Support` on macOS), readable by your user only, together with the address it belongs to: the agent never sends a token to a different address. The connection is plain WebSocket on your home network, so anyone listening on that network can read the token; see the protocol notes for what pairing does and does not protect.

## Try it with the simulator

In one terminal, start the simulator with the real WebSocket instead of its built-in mock agent, on the System page:

```bash
dash_sim --pc-link ws --page 1
```

In another, run the agent. The System page then shows this computer's numbers. Without `--pc-link ws` the simulator uses its mock agent and ignores the real one.

To try pairing, start the simulator with `--pair-open`, which opens the pairing window at once and prints the code in its log (the real device never logs the code), or open it from Settings > PC in the window. Add `--settings-cat 8` to start on that screen. The simulator keeps the pairing in `sim_settings.ini` between runs, like the device does in flash.

## Tests

```bash
go test ./...
```

The tests run the agent against a fake device and check every sample it sends against [../protocol/sys.schema.json](../protocol/sys.schema.json). One test reads the real machine and checks that too.

## Cross-compiling

```bash
GOOS=linux GOARCH=amd64 go build -o pc-agent
GOOS=darwin GOARCH=arm64 go build -o pc-agent
```

Both compile; neither has been run. On Linux and macOS the drive list may need a filter for removable media (`internal/metrics/fixed_other.go`).

## Layout

| Path | Job |
| --- | --- |
| `main.go`, `settings_cmd.go` | the commands (`run`, `pair`, `unpair`, `settings`, `set`, `autostart`), Ctrl+C, wiring |
| `internal/metrics` | reads the machine into a `Sample` (`System`) |
| `internal/usage` | asks Claude Code and Codex for their limits and the status pages for their word, every five minutes and on request, on goroutines of their own |
| `internal/link` | the protocol: the reconnecting session, `Pair`, and `Control` (read and patch settings) |
| `internal/config` | the saved device address and token |
| `internal/icon`, `internal/tray` | the drawing of the icon; the icon beside the clock and its menu |
| `instance_windows.go` | one agent per display; whether it was opened with a double click |

## Not done yet

- A settings screen: a local page the running agent serves and opens in your browser, so telemetry and settings share the one device link. Until then, `pc-agent settings` and `pc-agent set` on the command line.
- The token in the system's credential store (DPAPI, Keychain, Secret Service) instead of a file.
- Installing the agent (copy to a fixed folder), and autostart outside Windows (a launchd agent, a systemd user unit).
- CPU temperature and power (needs a kernel driver and administrator rights on Windows).
- Finding the device without typing its address.
