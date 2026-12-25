# PC link protocol

What the PC agent and the device say to each other over the WebSocket at `/ws`. The wider network API (REST, settings, pairing) is in [../docs/architecture.md](../docs/architecture.md) section 4; this folder is the exact definition of the PC telemetry part. The device's parser tests and the agent's tests read the files in `samples/`.

Current version: `proto` = 1. Status: the device side is implemented in `core/system/pclink.c` (messages and sessions) and `core/system/pairing.c` (pairing), tested against `samples/` (`core/tests/test_pclink.c`, `core/tests/test_pairing.c`). The transport is `hal_pclink_t`: on the board a WebSocket at `ws://dashboard.local/ws` (`platform/esp/web_server.c`). The simulator has two: a mock agent (`simulator/mock_agent.c`, the default) and a real WebSocket at `ws://localhost:8080/ws` (`platform/sim/websrv_sim.c`, started with `--pc-link ws`), so any client that speaks this protocol can drive the System page. The agent is `pc-agent/` (Go, console only for now); its tests check every sample it sends against `sys.schema.json`.

## Rules

- JSON text messages, one per WebSocket frame, UTF-8. Every message is an object with a `"t"` type.
- Unknown fields and unknown message types are ignored, so either side can add things without breaking the other. Adding an optional field does not change `proto`; changing a meaning does.
- A message over 4 KB is dropped and the link closed. A `sys` sample is about 450 bytes.
- Numbers are plain JSON numbers: no strings for numbers, no `null`. **A missing value is an absent field, never 0.**

## Messages

| Direction | `t` | Fields |
| --- | --- | --- |
| agent to device | `hello` | `proto` (int), `agent` (version string), `pc` (computer name, max 31 chars), `token` (optional: the token from pairing; leave it out when not paired) |
| device to agent | `welcome` | `proto`, `device` (firmware version string), `interval_ms`, `access` (`"telemetry"` or `"full"`; absent means `"telemetry"`) |
| device to agent | `error` | `code` (`proto`, `busy`, `auth`, `pair`), `msg` (short text); the device closes the link after it |
| agent to device | `pair` | `code` (the 6 digits on the device's screen, **as text**, so leading zeros survive), `pc` (computer name) |
| device to agent | `paired` | `token` (32 hex characters), `device` (firmware version); the device closes the link after it |
| device to agent | `settings` | the device's settings and their limits (full access only), see Settings below |
| agent to device | `get` | ask for `settings` again (full access only) |
| agent to device | `patch` | `id` (optional whole number, echoed back), `settings` (an object of changes) (full access only) |
| device to agent | `patched` | `id` (when one was sent), `ok`; on failure `error` and, for `bad_value`, `keys` |
| agent to device | `sys` | one telemetry sample, below |
| agent to device | `usage` | how much of the Claude and Codex limits is used, and whether the services work, see AI usage below |
| device to agent | `refresh` | `service` (`"claude"` or `"codex"`; absent means both): read the limits and the statuses now, see AI usage below |
| either | `ping`, `pong` | no fields; send `ping` after 10 s of silence and answer with `pong`; 15 s of silence closes the link |

A connection starts with either `hello` or `pair`, never both. `hello` needs no login: without a `token` the device links with `access: "telemetry"` and takes samples. With a `token` that is right, `access` is `"full"` (anything beyond telemetry, such as settings, needs it); with one that is wrong, the device answers `error` `auth` and closes, so the agent knows it must pair again (see Pairing below). A new WebSocket replaces the current one, and the device starts the new one from nothing (it waits for `hello` or `pair` again). On the board the page's own host is the device's address or `dashboard.local`. The device accepts its own `proto` and one older.

## Pairing

Telemetry needs no login. Anything more needs a **token**, which the device hands out once after the owner shows they are at the device.

1. On the device, Settings > PC > Pair a PC opens a pairing window and shows a 6-digit code.
2. The agent connects and sends `pair` with that code and its computer name, as the first message of a connection of its own.
3. If the code is right, the device makes a random token, answers `paired` with it, and closes. It keeps only a hash of the token and the PC's name. If the code is wrong or no window is open, it answers `error` with code `pair` (`msg` says which) and closes.
4. The agent saves the token and sends it in `hello` from then on. No code is needed again.

| Rule | Value |
| --- | --- |
| Code | 6 digits, random, shown only on the device's screen, never logged by the device |
| Window | 120 s from when it was opened; opening it again gives a new code |
| Wrong codes | 3, then the window closes (even the right code is then refused) |
| Token | 32 hex characters (128 random bits), sent once in `paired` |
| Kept on the device | the first 128 bits of SHA-256 of the token text, and the PC's name |
| PCs | one at a time; pairing again replaces the token, so the old one stops working |
| Forgetting | Forget in Settings > PC on the device removes it; `pc-agent unpair` removes the agent's copy |

The code only *authorises* a pairing; the token is not derived from it. Six digits fall to an offline guess in seconds, so the device judges every try itself and limits them.

What this does and does not protect: a web page in the owner's browser cannot pair or link (the WebSocket refuses any request that carries an `Origin` other than its own page), and a device on the network cannot pair without the code or link with full access without the token. It does **not** hide the traffic: the connection is plain WebSocket on the home network, so someone listening on that network while pairing, or later, can read the token. Someone on the network can also use up the three tries in a window (the owner opens a new one), and can drop a paired agent's link by connecting without a token, since a new connection replaces the old one. HTTPS or a key-exchange pairing would close the first of these later without changing the messages. `welcome.interval_ms` is how often the agent sends `sys`: 1000 by default, and **0 means pause**. The device may send `welcome` again with a new interval at any time. The agent sends one `sys` right after `welcome`, then follows the interval, and never sends faster than it.

The settings messages below share the same socket and do not affect telemetry.

## Settings

A paired agent (`access: "full"`) can read and change every setting except secrets. A telemetry-only agent cannot: its `patch` is answered `error` `not_paired` and its `get` is ignored; the link stays up either way.

- **State.** Right after `welcome` the device sends `settings`, and again whenever a setting changes on the device or through any editor (at most about four a second: a burst is one message), and whenever the agent sends `get`. Each one is the whole state: `settings` maps each key to its value, `limits` gives every integer key's `min`, `max` and `def`, and `st.list` has its `max` length. Under 4 KB, like every message.
- **Keys.** The flat dotted names of the device's settings table (`disp.bright`, `u.temp`, `home.pc`, and so on; the `settings` message lists them all, with their ranges, so this file does not). Two more are not integers: `st.list`, an array of stock symbols, and `loc.place`, the place the weather is for, `{"name","region","country","country_code","lat","lon"}` (absent while the device has no place saved; `name`, `lat` and `lon` are required in a patch, a country code is two letters).
- **Home and pages.** `home.pc`, `home.stocks`, `home.printer` and `home.plane` (0 or 1) say what Home shows. `home.hot` is the PC heat warning: 0, 1 or 2 for 80, 85 or 90 degrees C. `home.ai` (0 or 1) says whether Home shows the AI usage block. `pg.order` is the order of the pages after Home, one hex digit per position with the first page in the lowest digit (0 System, 1 Weather, 2 Stocks, 3 Printer, 4 Flights, 5 AI usage), so the default order is 0x453210, sent as the number 4534800; every page must appear exactly once, which `limits` cannot say, and a patch that breaks it is refused. An order of the first five pages alone, as older firmware wrote it, is still taken: AI usage is put after Printer. `pg.hide` has bit n set for each page n left out of the swipes (it keeps its tile on the all-pages screen). `pg.bar` (0 or 1, default 1) is the title bar with name and time over every page but Home; at 0 a page shows it only while it has a warning there.
- **Not here:** the Wi-Fi network and password, API keys and the pairing token (secrets are never sent and cannot be set), and anything that is not a stored setting (the manual clock's time).
- **Patch.** `settings` holds the keys to change. **All or nothing:** the device checks every member first, and if any is not allowed it changes nothing and answers `ok: false`, `error` `bad_value`, `keys` naming each offender. A member is not allowed when its key is unknown or given twice, when an integer key's value is not a whole number inside its range (a string, `true` or `null` is not a number here), or when a list or place is invalid. Symbols in `st.list` are made upper case, a place's text is reduced to the letters the screen's fonts have, and both are checked as strictly as the touch screen would. Other errors: `bad_json` (no `settings` object), `empty` (an empty object), `not_paired`, `unsupported` (the device was built without settings). A good patch answers `ok: true`, then the new `settings` follows, also when nothing changed.
- **Same door as the screen.** A patch goes through the same function as a touch on the device, so the two cannot disagree, and the device saves it the same way.

## AI usage

The agent's answer to "how much of my limits is used". It is a message of its own and not part of `sys`, because it changes every few minutes, not every second, and the device keeps showing it while the PC is off. An older device ignores it; an older agent never sends it. [usage.schema.json](usage.schema.json) describes it.

```json
{ "t": "usage", "now": 1800000000,
  "claude": { "read_at": 1799999940,
    "session": { "used_pct": 12, "resets_at": 1800012000 },
    "week": { "used_pct": 50, "resets_at": 1800300000 } },
  "codex": { "read_at": 1799999970,
    "week": { "used_pct": 33 } },
  "status": { "claude": "ok", "codex": "problem" },
  "answers": ["codex"] }
```

| Field | Meaning | Valid |
| --- | --- | --- |
| `now` | the PC's clock when the message is sent, Unix seconds | required, 2020 to 2100 |
| `claude`, `codex` | one service each; absent when there is nothing to show for it | |
| `read_at` | when its numbers were read, by the same clock | required, 2020 to 2100 |
| `session` | the 5-hour limit | at least one of `session` and `week` |
| `week` | the weekly limit, which began seven days before its reset | |
| `used_pct` | percent used | 0..100, required in a window |
| `resets_at` | when the window starts again, Unix seconds | optional, 2020 to 2100 |
| `status.claude`, `status.codex` | what the service's public status page says about the parts that are used: `ok`, `problem` (any of them not fully working, maintenance included) or `down` (a major outage of any) | optional; absent means not known |
| `answers` | the services whose `refresh` this message answers | optional |

The agent sends it after `welcome`, after each reading of the limits (about every five minutes) and after each reading of a status page, also while `interval_ms` is 0. Each message **replaces** the one before, so a service that is absent is gone; before its first successful reading the agent sends none. It needs no pairing. The device reads ages and passed resets against `now` plus the time since the message came, so its own clock does not matter. A status needs no numbers to be sent along: it comes also for a service that is absent here, as long as the agent has something to say at all. A field out of range or a status word it does not know is dropped by itself, a window without `used_pct` is dropped, a service without `read_at` or without a window is dropped, and a message without a usable `now` is dropped whole. Nothing about the accounts is ever sent.

**Status.** With every reading of the limits, and on a `refresh`, the agent reads `https://status.claude.com/api/v2/summary.json` and `https://status.openai.com/api/v2/summary.json` (no login; neither waits for the limits or fails with them). It counts only the components the owner uses, by name; a name that is missing is skipped, and with none found the status is not known. It also leaves a status out after three failed readings in a row, or when the last good one is older than 20 minutes. The device shows none with the PC gone, or when the last `usage` message is older than 20 minutes.

**Refresh.** A tap on the refresh icon of a service sends the agent `{ "t": "refresh", "service": "claude" }`. Without `service` it means both. It needs no pairing. An older agent ignores it, as every unknown message. The agent reads that service's limits and both statuses at once, and sends a `usage` message with the service in `answers` when the reading ends. The same service is read at most once in 30 seconds, never twice at a time, and not during the three hour wait after an answer that was not free; a tap that meets one of these limits is answered at once with the numbers already known. The device waits for the answer or newer numbers, at most 30 seconds.

## The `sys` sample

Every block and every field is optional. A sample **completely replaces** the previous one: a field absent now is missing now, not "keep the last value". If the agent loses a sensor it just stops sending that field and the block on the device disappears.

```json
{ "t": "sys", "seq": 1042,
  "cpu":  { "load": 57, "temp": 65, "clock_ghz": 4.8, "power_w": 88, "tdp_w": 125 },
  "gpu":  { "name": "RTX 4080", "load": 92, "temp": 77, "clock_ghz": 2.4,
            "vram_used_gb": 9.8, "vram_total_gb": 16 },
  "ram":  { "used_gb": 14.3, "total_gb": 32 },
  "net":  { "name": "Ethernet", "down_bytes_s": 15000000, "up_bytes_s": 2300000, "ping_ms": 12 },
  "disks": [ { "id": "C:", "used_pct": 62, "total_gb": 953 },
             { "id": "D:", "used_pct": 81, "total_gb": 1863 } ] }
```

| Field | Unit | Valid range | Used by |
| --- | --- | --- | --- |
| `seq` | counter | integer >= 0; restarts at 0 when the agent restarts | the device counts gaps for the log; no effect on display |
| `cpu.load`, `gpu.load` | percent | 0..100 | ring, number, 60 s trend, Home PC line |
| `cpu.temp`, `gpu.temp` | degrees C | 0..150 | chip (amber from 75, coral from 85), Home PC line |
| `cpu.clock_ghz`, `gpu.clock_ghz` | GHz | 0..10 | chip |
| `cpu.power_w` | watts | 0..1500 | CPU power bar and the number beside the name |
| `cpu.tdp_w` | watts | above 0, up to 1500 | the bar's full scale; without it the power bar is dropped |
| `gpu.name` | text | max 31 chars | block header |
| `gpu.vram_used_gb`, `gpu.vram_total_gb` | GB | used 0..total; total above 0, up to 1024 | VRAM bar; both are needed |
| `ram.used_gb`, `ram.total_gb` | GB | used 0..total; total above 0 | memory ring or number |
| `net.name` | text | max 23 chars | Network header (adapter name) |
| `net.down_bytes_s`, `net.up_bytes_s` | bytes per second | 0..10^10 | numbers and trend, shown as MB/s |
| `net.ping_ms` | ms | 0..5000 | ping chip; **omitted when the ping failed** |
| `disks[].id` | text | drive letter such as `C:`, max 7 chars | Disks list |
| `disks[].used_pct` | percent | 0..100 | used percent and bar (amber from 80, coral from 90) |
| `disks[].total_gb` | GB | above 0 | capacity text |

Notes:

- **GB means 2^30 bytes**, the figure Task Manager and Explorer call GB, so the numbers match what the owner sees on the PC. In the UI, 1 MB/s is 10^6 bytes per second.
- Rates are bytes per second so no one has to guess between MB/s and Mbit/s.
- Percent fields are percent, not 0..1.
- `disks` holds fixed drives only (no USB sticks, no optical drives), at most 8, in display order (the agent sorts by letter). An unplugged drive is simply absent from the next sample. An empty array means the same as no `disks`.
- Not sent in v1: per-core load, per-process data, uptime, GPU power. They can be added later as optional fields without changing `proto`.

### What the device does with a sample

1. A field outside its valid range or of the wrong type is dropped by itself (treated as missing); the rest of the sample is still used. A `disks` entry missing any of its three fields is dropped. A message that is not valid JSON, has no `t`, or has a `sys` that is not an object is dropped whole and counted.
2. A `used` above its `total` drops both (RAM, VRAM).
3. The result replaces the `sys` record in the store and marks it fresh. Freshness is as in `core/system/telemetry.h`: fresh under 5 s, stale up to 15 s, then the System page content and the Home PC line are dropped.
4. For the 60 second trends the device keeps its own ring of the last 60 values of CPU load, GPU load, download and upload, one per received sample. The agent never sends history. After a reconnect the trend continues where it was; the gap is not filled.

### Samples

`samples/` holds the messages the tests use. The expected result is described here, not in the files.

| File | Shows |
| --- | --- |
| `hello.json`, `hello-unpaired.json` | the handshake from the agent: with a token, and without one (telemetry only) |
| `welcome.json`, `welcome-telemetry.json` | the device's answer with `access` `full` and `telemetry` |
| `pair.json`, `paired.json`, `error-pair.json` | pairing: the agent's code, the device's token, and a refusal |
| `settings.json`, `get.json` | a (shortened) settings state and the request for it |
| `patch.json`, `patched.json`, `patched-error.json` | a patch with an integer key, the list and a place, and the two kinds of answer |
| `sys-full.json` | everything present, two drives |
| `sys-minimal.json` | Windows counters only, no sensor driver: CPU load, RAM, network without ping, one drive |
| `sys-no-gpu.json` | no `gpu` block: the GPU slot is left out of the page |
| `usage.json`, `usage-one.json` | AI usage with both services, and with one whose 5-hour limit has no reset time |
| `usage-status.json`, `refresh.json` | one service's numbers with both statuses and the answer to a refresh, and the device asking for one |
| `usage-bad-values.json` | Expect: the Claude 5-hour window (140 percent) dropped, the week kept without a reset time; all of `codex` dropped |
| `sys-bad-values.json` | `cpu.temp` 300, `gpu.load` 140, `ram.used_gb` above total, drive `D:` with `used_pct` -5. Expect: `cpu.temp`, `gpu.load` and all of `ram` missing; `cpu.load`, `gpu.temp` and the network kept; drive `D:` dropped, `C:` kept |
