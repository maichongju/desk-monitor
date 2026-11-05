# PC link protocol

What the PC agent and the device say to each other over the WebSocket at `/ws`. The wider network API (REST, settings, pairing) is in [../docs/architecture.md](../docs/architecture.md) section 4; this folder is the exact definition of the PC telemetry part. The firmware parser tests and the agent tests are meant to read the files in `samples/`.

Current version: `proto` = 1. Status: the device side is implemented in `core/system/pclink.c` and tested against `samples/` (`core/tests/test_pclink.c`). The transport is `hal_pclink_t`. The simulator has both ends of it: a mock agent (`simulator/mock_agent.c`, the default) and a real WebSocket at `ws://localhost:8080/ws` (`platform/sim/websrv_sim.c`, started with `--pc-link ws`), so any client that speaks this protocol can drive the System page. The Windows agent is not written yet.

## Rules

- JSON text messages, one per WebSocket frame, UTF-8. Every message is an object with a `"t"` type.
- Unknown fields and unknown message types are ignored, so either side can add things without breaking the other. Adding an optional field does not change `proto`; changing a meaning does.
- A message over 4 KB is dropped and the link closed. A `sys` sample is about 450 bytes.
- Numbers are plain JSON numbers: no strings for numbers, no `null`. **A missing value is an absent field, never 0.**

## Messages

| Direction | `t` | Fields |
| --- | --- | --- |
| agent to device | `hello` | `proto` (int), `agent` (version string), `pc` (computer name, max 31 chars), `token` (optional, ignored in v1) |
| device to agent | `welcome` | `proto`, `device` (firmware version string), `interval_ms` |
| device to agent | `error` | `code` (`proto`, `busy`; `auth` is kept for a later login), `msg` (short text); the device closes the link after it |
| agent to device | `sys` | one telemetry sample, below |
| either | `ping`, `pong` | no fields; send `ping` after 10 s of silence and answer with `pong`; 15 s of silence closes the link |

`hello` must be the first message. v1 has no login (architecture.md 4.1), so the device accepts any `hello`; the optional `token` field is kept so a login can be added later without changing `proto`. A new WebSocket replaces the current one. The device accepts its own `proto` and one older. `welcome.interval_ms` is how often the agent sends `sys`: 1000 by default, and **0 means pause**. The device may send `welcome` again with a new interval at any time. The agent sends one `sys` right after `welcome`, then follows the interval, and never sends faster than it.

`settings`, `patch` and `status` share the same socket and are defined in architecture.md 4.3; they do not affect telemetry.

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

`samples/` holds the messages the tests will use. The expected result is described here, not in the files.

| File | Shows |
| --- | --- |
| `hello.json`, `welcome.json` | the handshake |
| `sys-full.json` | everything present, two drives |
| `sys-minimal.json` | Windows counters only, no sensor driver: CPU load, RAM, network without ping, one drive |
| `sys-no-gpu.json` | no `gpu` block: the GPU slot is left out of the page |
| `sys-bad-values.json` | `cpu.temp` 300, `gpu.load` 140, `ram.used_gb` above total, drive `D:` with `used_pct` -5. Expect: `cpu.temp`, `gpu.load` and all of `ram` missing; `cpu.load`, `gpu.temp` and the network kept; drive `D:` dropped, `C:` kept |
