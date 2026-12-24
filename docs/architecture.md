# System architecture (draft 1)

Status: draft for review, written 2026-11-02 once the page mockups were complete. It turns [design.md](design.md) (what the device shows and does) into a software structure. The layers, pages, providers, web page and PC link are built in the simulator. On the board, the screen, touch, backlight, saved settings, sleep, Wi-Fi, network time, live weather, stocks and flights, the web page, the PC link and the printer run. Values marked "starting value" are to be tuned on the real device. Items under "Open decisions" need an answer before the milestone that depends on them.

## 1. Parts and how they connect

```
 Internet                          Wi-Fi (LAN)                          PC (Windows)
 Open-Meteo, Yahoo,                +-------------------------+          +---------------+
 geo-IP, SNTP          <---HTTPS-->|   Device (ESP32-P4)     |<--WS---->|   PC agent    |
                                   |   firmware              |  telemetry|  (Go, tray)  |
 Browser (any LAN PC)  <---HTTP--->|   web page + REST + WS  |  + control|               |
                                   +-----------+-------------+          +---------------+
                                               | SDMMC
                                          microSD (packs)
```

- **Device** owns all state: settings, watchlist, layouts, cached data. It fetches weather, stocks, time and location itself, so Home, Weather and Stocks work with the PC off.
- **PC agent** only adds PC telemetry and gives a second way to edit settings. The device is the server; the agent connects to it. This keeps the device's address and token the only pairing data and lets the web page and agent use the same API.
- **Web page** is static files stored in flash and served by the device. It talks to the same API as the agent.
- **Simulator** runs the same `core/` and UI code on a PC with a fake platform layer (section 3), so most of the product is testable before the board is in hand.

## 2. Layers inside the firmware

```
 ui/            LVGL pages and widgets                   reads view-models, sends intents
 ---------------------------------------------------------------------------------------
 core/          data store, providers, settings, layouts, assets, scheduler (portable C)
 ---------------------------------------------------------------------------------------
 platform/      HAL interfaces: http, ws, storage, nvs, time, wifi, display, input, power
   esp/         ESP-IDF implementation (esp_http_client, esp_websocket, NVS, SDMMC, esp_hosted)
   sim/         PC implementation (libcurl or WinHTTP, SDL, files)
```

`core/` holds the portable logic (today: PC telemetry state, records and freshness, settings, clock formatting, logging); the data store, providers and scheduler grow into it. `ui/` holds the LVGL code. Rule: nothing above `platform/` includes an ESP-IDF or SDL header. Everything below the UI is plain C (C23) with no LVGL, so it has unit tests.

Inside `core/`, modules sit in folders by what they are about, and include each other with the folder in the path (`#include "weather/weather.h"`). A folder may include only the folders listed here, and `ui/` and `platform/` may include any of them:

| Folder | Holds | May include |
| --- | --- | --- |
| `base/` | `json`, `logger`, `rec`, `scheduler`, `store` | nothing outside `base/` |
| `place/` | `place`, `geocode`, `ipgeo`, `city_search` | `base/` |
| `stocks/` | `stocks`, `yahoo`, `stocks_fetch`, `stock_search`, `stock_view`, `stock_edit` | `base/`, `place/` |
| `system/` | `telemetry`, `pclink`, `sysview`, `usage` | `base/` |
| `weather/` | `weather`, `openmeteo`, `weather_view`, `weather_draw`, `weather_fetch` | `base/`, `place/`, `settings` |
| top level | `settings`, `records`, `clockfmt`, `home_rows`, `home_text`, `bedside`, `focus`, `top_bar`, `wifi`, `keys`, `settings_view` | any folder |

`settings` and `records` sit at the top level because they gather types from several folders (`settings` holds a place and the watchlist, `records` holds the telemetry record). A new module goes in the folder of its subject; a folder needs two or more modules.

### 2.1 Data store

One in-memory **store** holds every data item the UI can show, each as a typed record with a freshness stamp. This is the "data names" idea from design.md section 3.

```c
typedef struct { bool valid; float v; } opt_f32_t;        /* exists today */

typedef enum { SRC_NONE, SRC_LIVE, SRC_CACHED } src_t;

typedef struct {            /* common header of every record */
    uint32_t updated_ms;    /* monotonic time of last good update */
    uint32_t max_age_ms;    /* after this the record is stale */
    src_t    src;
    uint16_t version;       /* bumped on every change; UI redraws when it differs */
} rec_hdr_t;
```

Records: `time`, `weather` (now, hourly and daily), `stock[8]` (quote, session, series, returns), `sys` (cpu, gpu, vram, ram, disks[], net), `device` (wifi, sd, battery-free status flags), `usage` (the Claude and ChatGPT limits the PC agent reads, with what the two status pages say, whether the PC is linked and which refreshes it has answered).

Rules:
- **Single writer per record** (its provider), many readers. Writers fill a private copy and publish it with one pointer swap under a short mutex, so the UI never reads a half-updated record.
- **Missing is explicit** (`valid=false`), never 0 (design principle 3). Freshness (fresh, stale, offline) is computed from `updated_ms` and `max_age_ms` on read, not stored, so it cannot go out of date.
- **Cache to flash**: weather and the stock quotes are written to NVS or the data partition at most every 15 minutes (wear), and loaded at boot so a restart shows stale-but-real data, marked stale, instead of a loading state.
- The UI polls `version` once per refresh tick (about 4 Hz for most widgets, 1 Hz clock, trends on new data). No callbacks into LVGL from other tasks.

### 2.2 Providers

A provider is a small module with `init`, `tick(now)` and a declared **descriptor** (capabilities, markets, key need, rate budget, as already specified for stocks). The scheduler owns timing; providers never sleep.

| Provider | Source | Writes | Cadence |
| --- | --- | --- | --- |
| `time` | SNTP; the zone rule of the place (`core/place/tz.c`, IANA name saved) | `time` | display 1 s, sync at boot and daily |
| `location` | geo-IP lookup (Auto) or search result (Manual) | place, timezone, country | on Wi-Fi change, else once a day |
| `weather_openmeteo` | Open-Meteo forecast | `weather_*` | 15 to 30 min |
| `ipgeo` | ipwho.is lookup of the network address (Location, Auto) | place for `weather_fetch` | daily, and on every Wi-Fi join |
| `geocode` | Open-Meteo geocoding search (Location, Manual) | one request when the user submits a city | on demand |
| `stocks_core` + `yahoo` | see design.md "Stock providers" | `stock[]` | 1 min open, slower closed |
| `pc_link` | WebSocket from the agent | `sys` | pushed, 1 s |

Failure policy, the same for all: back off exponentially (30 s to 15 min), keep the last good record and mark it stale (v2-guide.md section 7 says how that looks). A provider that fails never blocks another; each HTTP call has a hard timeout (10 s starting value).

### 2.3 Scheduler, net manager and tasks (ESP-IDF)

The scheduler (`core/base/scheduler.c`) is also the **net manager**. No code on the UI task waits on the network. Every provider that does is a job of the net manager, run by a small pool of worker tasks:

- **Priority.** A free worker takes the due job with the highest priority, and among equals the one that has waited longest. Urgent: something the user is waiting for. High: the data of the page on screen. Normal: the cards of Home, the location lookup, the printer link. Low: the details that only decorate (flight routes and types, the plate picture). `sched_set_priority()` lets the shell raise a job while its page is shown.
- **One run per job.** A job is never run by two workers at once, so a provider keeps its state without locking against itself. A trigger that arrives while it runs makes it run again as soon as it ends.
- **Shared state.** Whatever a provider shares with the UI has a lock (`hal_lock_t`, never recursive; order: the provider's lock, then the store's). The UI changes a provider only through its setters. A run that was overtaken by a change (a new place, a new radius) returns `NET_CANCELLED` and publishes nothing.
- **Status.** A job returns a `net_result_t` (`core/base/net_status.h`): `NET_OK`, `NET_NOT_FOUND` (a valid "no such thing", counted as success), `NET_NO_CONNECTION`, `NET_TIMEOUT`, `NET_RATE_LIMITED` (with the server's retry-after), `NET_SERVER_ERROR`, `NET_BAD_REPLY`, `NET_CANCELLED` and the catch-all `NET_ERROR_OTHER` (with the platform's raw code). The HAL's `hal_http_result_t` becomes one in a single place, `net_from_http()`. The scheduler backs off by status: no connection looks again every 10 s without climbing the back-off, a rate limit waits at least what the server asked, a cancelled run goes again at once, every other failure doubles from 30 s up to 15 min. `sched_last()` gives a screen the last status of a job.
- **Leaving a page.** The shell pauses the jobs the new page does not need at once, and `sched_pause()` asks a request already in flight to stop: fetchers pass `sched_cancelled` as `hal_http_req_t.cancelled`, the HAL polls it (libcurl's progress callback, about once a second) and drops the request with `HAL_HTTP_ERR_CANCELLED`, which is `NET_CANCELLED`, so the worker is free within about a second and the plane or symbol is not marked as failed. `sched_stop()` does the same for shutdown. **Arriving** is the other way round: a page's jobs resume only after it has stayed on screen for 400 ms (`FEEDS_SETTLE_MS`), so swiping through pages starts no request nobody looks at.
- **One wiring.** `ui/feeds.c` adds the fetch jobs, pauses them by page and applies settings and a found place, for the simulator and the board alike. With the screen off or showing the bedside clock only the weather goes on (it is what a waking screen shows first, and it brings the time zone); stocks and planes rest and are asked at once on waking. The refresh icon of Weather and Stocks runs that page's jobs early (`feeds_refresh_page`), except a job that is backing off after failures; `core/reload.c` spaces the taps.
- **Workers on the board.** Two, each with a 16 KB stack in PSRAM (the printer link and the plate picture are jobs on them; about 7 KB used). Every job runs again when the network comes (back), once the time is known.
- **Flights** are two jobs for that reason: the positions (high, every 8 s) and the route and type lookups (low, one request per second), so the slow decoration never holds up the radar.
- **Cheap local jobs** (time, PC link) stay on a second scheduler stepped by the main loop, because the web server they use is polled from there.

| Task | Priority | Stack | Role |
| --- | --- | --- | --- |
| `ui` (LVGL timer handler) | 5, core 0 | 32 KB (about 7 KB used) | only task that touches LVGL |
| `slide` | high, core 0 | 4 KB | copies finished pictures into the frame buffer during a swipe, while the menu or the all-pages screen slides, and while that screen scrolls |
| `touch` | high | 4 KB | reads the touch controller when it signals |
| LVGL draw threads (2) | LVGL | 8 KB each (about 1.3 KB used) | drawing |
| `net` workers (2 to 4, `sched_start_workers`) | medium | 8 KB each | the net manager: Wi-Fi events, and every job that waits on the network, taken by priority, one run per job at a time |
| `httpd` | medium | 6 KB, in PSRAM | web page, REST, WebSocket server; API requests are handed to the `ui` task |
| `store` (writer) | low | 4 KB | NVS and SD writes, flushes caches |
| esp_hosted / lwIP | system | | Wi-Fi to the C5 over SDIO |

Providers run one at a time on the `net` task. HTTPS to three or four hosts at modest cadence does not need parallel requests, and one TLS session at a time keeps RAM predictable (a TLS session is roughly 40 to 50 KB, starting estimate). The `ui`, `slide`, `touch` and draw tasks exist on the board; the rest are starting values for the stages that add them.

LVGL is single-threaded. Any code outside the `ui` task asks the UI to do something by posting to a queue (`ui_post(intent)`); the `ui` task also reads the store snapshot. This avoids `lv_lock()` scattered through app code.

### 2.4 Settings

One **settings struct** is the source of truth, kept in NVS (small values). There is no schema version: each key is read by itself and a missing or out-of-range one takes its default.

| Group | Keys (examples) | Notes |
| --- | --- | --- |
| `net` | wifi ssid and password, hostname | password never sent over any API |
| `place` | location mode and name, lat/lon, zone mode and IANA name, time format, clock mode | |
| `units` | temperature, wind (each Auto or fixed) | thresholds are stored in km/h |
| `display` | brightness, sleep after, auto turn-off window, bedside window and mode | |
| `home` | PC, stocks, printer and closest plane on or off, heat limit, auto bedside | |
| `stocks` | watchlist[8], extended hours, refresh | |
| `pages` | order, hidden pages | |
| `pair` | hash of the paired PC agent's token, and that PC's name | not a `settings_set` group: kept in its own two keys (`pair.hash`, `pair.pc`) by `core/system/pairing.c`, written at once, never sent out |

Mechanics: every change goes through `settings_set(group, patch)`, which validates (clamps and rejects unknown values), applies, notifies interested modules by group, and schedules a debounced NVS write (2 s). Touch, web page and PC agent all call this one function, so the three editors cannot disagree. A restart made by the program writes what is still waiting (`board_on_restart()`). On the board the store is NVS, namespace `dash` (`platform/esp/kv.c`): an unchanged value is not written again, a power cut leaves each key old or new, and the partition is erased only when ESP-IDF says it must (no free page, or a newer format). The largest possible set takes 140 of the 756 entries of the 24 KB partition. Secrets are write-only through the API: the device answers "key set: yes/no", never the key. NVS is not encrypted in v1 (open decision 4).

### 2.5 Assets and SD packs

Implemented as specified in design.md "SD card packs". Structure:
- `assets` module scans the card at boot and on insert/Reload, validates manifests (size, CRC, format, firmware version), and builds a **resolver** table: slot name to built-in or pack asset.
- The UI never opens files. It asks `asset_font(slot)`, `asset_image(id)`, `asset_theme()`, `asset_layout(page)` and always gets an answer (built-in on any failure).
- The image cache is a size-bounded LRU in PSRAM (8 MB starting value).
- The card is read-only for packs in v1 except the optional `wifi.json` first-boot import (read, then the user deletes it). The saved log (section 2.7) is what the program writes to it.

### 2.6 Display and power

The `display` module owns brightness (PWM, applied immediately while the slider moves, stored 1 s after the last change), idle sleep, the Auto turn-off window and the bedside screen. What the screen shows (pages, bedside clock, off) is decided by `core/screen_power.c` (a bedside clock started from the menu is kept apart from the automatic one: only a touch ends it) and applied by `ui/shell.c`; a touch that wakes the screen is swallowed, not delivered as a tap. While it is off LVGL draws nothing; on waking the pages are refreshed and one picture is shown before the backlight comes on. Backlight is the SY7200 enable/PWM line, driven by MCPWM at 25 kHz on GPIO30 (the LEDC driver of ESP-IDF 6.1 faulted on this chip). The rules are in design.md section 6.

### 2.7 Logging

`core/base/logger` is the one way any module reports what it is doing. Modules call `LOG_E`, `LOG_W`, `LOG_I` or `LOG_D` with a printf-style message; they never call `printf` or `ESP_LOGx`.

- **Component tag.** Each `.c` file that logs declares its component once with `#define LOG_TAG "net"` before using the macros. The tag is the module name, so a typo cannot invent a new component, and a file without `LOG_TAG` does not compile. Sinks receive the tag, and levels can be set per tag.
- **Call site (optional).** Building with `-DLOGGER_SOURCE_LOCATION=1` prepends `file.c:123` to every message. It is off by default because the file name strings cost flash.
- **Sinks are the caller's choice.** The logger formats nothing for output itself: it hands each finished line to every registered sink (`hal_log_sink_t` in `hal.h`, up to 4). Startup code decides which sinks exist, so `core/` stays free of platform headers.
- **Levels.** Error, warn, info, debug. Calls below `LOGGER_MIN_LEVEL` are compiled out. At runtime a global level (default info) applies, and up to 8 tags can override it in either direction, for example debug for one provider only.
- **Clock.** Timestamps come from a monotonic ms clock the caller registers; without one every line is stamped 0.
- **No malloc.** Lines are formatted into a 192-byte stack buffer; longer messages are cut and end in "...". Line layout: `[    12.345] I net: joined home ch 6`.
- **Setup rule.** Register the clock, level and sinks once at startup before other tasks log. The sink table is not locked.
- **Simulator sinks:** console (stdout) and a file, `dash_sim.log` next to the executable and rewritten each run (`--log-file`, `--debug`).
- **Board sink:** forwards to `esp_log` (`platform/esp/services.c`).
- **Saved log (board):** a second sink writes the log to the memory card (below).
- **Later:** a way for the PC agent to show recent lines. Not on the web page, which has no login.

**The saved log.** `core/logsave.c` decides what goes where and is tested on a PC; it reaches the files through `hal_logfs_t` (the card: `platform/esp/card.c`; a folder: `platform/sim/logfs_sim.c`, the simulator's `--log-dir`). `platform/esp/logtask.c` is its low priority task on the board; the UI task never touches the card.

- Saved: the start with the reason of the last reset, the logger's lines, ESP-IDF's own warnings and errors, connection changes, and once a minute the free memory and the uptime.
- Never saved: passwords, tokens, network names, addresses, device names or serials, the place, or which aircraft are near. Addresses, queries of URLs and whatever follows `ssid` or `password` are also cut out of every line, but a new log call must not rely on that.
- Lines gather in PSRAM and are written every 5 s, an error almost at once.
- The last 20 lines are also kept in RTC memory, so after a crash or a restart they are written again under "the last lines before the reset". A power cut loses them.
- Files are `dashlog/log-NNNNNN-YYYY-MM-DD.txt` (`nodate` until the time is known), one a day or more, each at most an eighth of the size limit and never over 1 MB. The lowest number is the oldest. Only files of that pattern are ever removed.
- Settings keys: `log.save` (on), `log.size` (1, 5, 20 or 100 MB, default 5), `log.all` (keep everything; off), `log.detail` (debug lines; off). Settings > Developer has them, with the size saved and a Delete (v2-guide.md). With keep everything, or when the card has less than 64 MB free, saving stops instead.
- No card, a full one or a failing one: the program runs as usual and says so once. A full or failing card is tried again every minute; one that was not there at the start is found at the next restart. The card is never formatted.
- The card shares the SDMMC controller with the radio (slot 0, the radio on slot 1), so it must never be torn down: `card.c` leaves the controller's start to the radio. Measured: writing 4 KB every 200 ms did not slow swiping, the menu, the web page or the feeds.
- Reading it, in the measuring build over USB: `log list`, `log tail N`, `log read NAME`.

## 3. Platform layer (HAL) and the simulator

Small interfaces, one implementation each for ESP and the simulator:

| Interface | ESP | Simulator |
| --- | --- | --- |
| `hal_http_t` (`hal.h`: get with a chunked sink, timeout, cancel) | `platform/esp/http.c`: its own GET on esp-tls and `http_parser`, so every wait is short and a cancel takes effect within a fraction of a second; certificate, name and dates always checked (the dates against network time); idle connections are kept and reused | libcurl |
| `hal_pclink` (`hal.h`: connected, recv, send, close, all polled) | the WebSocket server at `/ws` | `simulator/mock_agent.c`, a mock agent that speaks the protocol (the simulator's controls window switches it between live, absent and the other modes) |
| `hal_ws_server` | esp_http_server WebSocket | `platform/sim/websrv_sim.c`: the same small socket server as the web page, with the WebSocket framing in `ws_proto.c` (tested on its own); `--pc-link ws` makes it the PC link |
| `hal_kv` (settings) | NVS | JSON file |
| `hal_fs` | FATFS on SD and data partition | host folder |
| wall-clock time | the chip's clock (`platform/esp/services.c`), kept across a reset; `core/time_mark.c` says whether it is real and from whom. `platform/esp/sntp.c` keeps the network's time as its own offset, so a time set by hand is not overwritten; `firmware/main/time_keeper.c` publishes the clock in the place's zone | system clock, in the place's zone once it is known |
| `hal_log_sink` | `esp_log` | console and `dash_sim.log` |
| `hal_clock`, `hal_lock`, `hal_runner` (scheduler and store) | `esp_timer`, FreeRTOS mutex, `xTaskCreate` with the stack in PSRAM | host monotonic clock, Win32 or pthread mutexes, one detached thread per net worker; the local scheduler is still stepped by the main loop (`hal_sim_runner` spawns nothing) |
| `hal_wifi` (`hal.h`: scan, connect, disconnect, status, all polled) | `platform/esp/wifi.c` over esp_hosted / esp_wifi_remote, all radio calls on one task; when to try again is `core/wifi_link.c`; ESP-IDF keeps no copy of the password (`core/wifi.c` saves it) | fake radio: six networks, connected to Home-WiFi at start; a secured network takes any password of 8 to 63 characters |
| display and touch (no `hal.h` interface: LVGL's display and input drivers) | MIPI-DSI and AXS15260D, I2C touch (`platform/esp/`) | SDL window and mouse |
| `hal_backlight` (`hal.h`) | MCPWM | none: the shell draws a see-through layer |
| `hal_slide` (`hal.h`: begin, show, lay, bands, wait) | finished pictures, or strips of them, copied by the PPA | none: LVGL draws every step |

**Full-screen pictures.** The pages (seven, and Settings) do not have a background each: they share three (`ui/block.c`; which page holds which is `core/page_pool.c`). A page takes one when LVGL is about to draw it, on screen or into a picture of it, and draws it from its block list, which it keeps; the one it takes is the one needed longest ago among the pages not on screen. So that nobody waits for that drawing, the page slide gives a neighbour its background one step before it makes its picture, and a finger on a tile of the all-pages screen readies that page. What composes its own picture over the blocks (`block_copy_under()`) gets the same pixels from the block list when the page holds no background. Besides these there are three full-screen pictures, made once: two of the page slide (`ui/slide.c`) and one of the pull-down menu (`ui/menu.c`). The all-pages screen (`ui/all_pages_screen.c`) has none of its own. It slides with the menu's picture; the two are never open together, and the shell closes it before the menu opens. While it is open, the tiles do not scroll and nobody touches it, the page under it is drawn into that picture ahead (again every 10 s), so that closing starts without drawing the page first. With more than eight tiles it draws each row once, two to a picture, and puts the screen together from strips of them while it scrolls (`core/all_pages.c` says which row lies where). For that it borrows the page slide's two pictures (`slide_lend()`), which then makes none until they are back. Its tiles share two small grounds, drawn when it opens and freed when it closes.

The simulator can also replay recorded JSON replies (Open-Meteo, Yahoo) and inject faults (timeout, 429, bad JSON, missing fields) to drive the loading, stale and offline states without the network. This is how the states of v2-guide.md section 7 get tested.

## 4. Network API

One schema, three clients (browser, PC agent, later USB). JSON text messages. Versioned with a `proto` integer; the device accepts its own version and one older.

### 4.1 Transport and auth

- Device advertises `dashboard.local` (mDNS) and a service `_deskdash._tcp`. HTTP on port 80, WebSocket at `/ws`.
- **The web page has no login** (decided 2026-11-04). Anyone on the home network can open the page and change what it exposes, which is the stocks watchlist only. Secrets stay write-only, and the page exposes none.
- **The PC agent has two levels** (decided 2026-11-05, because the agent is meant to change settings, not only send numbers). Without a token it links as `telemetry`: it can feed the System page and nothing else, no login needed. With the token it got from **pairing** it links as `full`, which is the gate for reading and changing settings. Pairing is section 4.5.
- Plain HTTP on a home LAN in v1. HTTPS with a self-signed certificate is a later option (open decision 5).

### 4.2 REST (web page)

The page edits one setting in v1, the stocks watchlist (`st.list`); everything else stays touch-only, and the user decided it should stay that way. Settings are flat dotted keys, the same names as the key table in `settings.c`. The logic is `core/webapi.c`, one function from request to status and JSON, so the simulator's server and `esp_http_server` are thin adapters.

| Method and path | Purpose |
| --- | --- |
| `GET /api/state` | the watchlist, its limit, protocol and firmware version |
| `PATCH /api/settings` | `{"st.list": [...]}` replaces the whole list; a bad symbol, a duplicate or too many gives 400 and changes nothing |
| `GET /api/stocks/search?q=` | provider symbol search, used by Add stock |
| `PUT /api/keys/<name>` | set an API key (write-only) |
| `GET /api/assets` | pack list and state |
| `POST /api/assets/reload` | re-scan the card |
| `POST /api/reboot` | restart |

### 4.3 WebSocket (agent and live web page)

Every message is `{ "t": "<type>", ... }`.

| Direction | `t` | Content |
| --- | --- | --- |
| agent to device | `pair` | the 6-digit pairing code and the PC name, instead of `hello` (section 4.5) |
| device to agent | `paired` | the new token, once (section 4.5) |
| agent to device | `hello` | `proto`, agent version, PC name, `token` (optional: none means telemetry only) |
| device to agent | `welcome` | `proto`, device version, wanted telemetry interval, `access` (`telemetry` or `full`) |
| agent to device | `sys` | telemetry sample (below), every 1 s |
| agent to device | `usage` | the Claude and Codex limits and whether the services work, about every 5 minutes (protocol/README.md, "AI usage") |
| device to agent | `refresh` | read the limits of one service, or both, and the statuses now |
| device to agent | `settings` | full access only: every non-secret setting and its limits, after `welcome`, on every change and on `get` (secrets are never sent) |
| agent to device | `get` / `patch` | full access only: ask for the settings again / change settings, all or nothing, answered by `patched` (protocol/README.md, "Settings") |
| device to client | `status` | provider status changes (so web page shows live state) |
| either | `ping` / `pong` | 10 s; no traffic for 15 s closes the link |

**Telemetry sample.** Every field is optional; an absent field is a missing value, never 0. Units fixed in the schema.

The exact fields, units, ranges and handshake (`hello`, `welcome`, `error`) are defined in [../protocol/README.md](../protocol/README.md), with a JSON schema and sample messages next to it. Rates are bytes per second, GB means 2^30 bytes, and the device builds the 60 second trends itself.

Rules: the device ignores unknown fields (forward compatible), drops values outside sane ranges (negative, load over 100, NaN), and builds the `sys` record from what is present. `seq` lets the device notice dropped samples. If the agent loses a sensor mid-run it just stops sending that field and the block disappears on the device (design: PC data is optional). When the link drops, the whole `sys` record goes stale, then the System page content and the PC blocks on Home are dropped after 15 s (existing `TELEMETRY_OFFLINE_AFTER_MS`).

The JSON schema and sample messages live in `protocol/` and are used by both the firmware parser tests and the agent's tests.

### 4.4 Agent connection logic

Find the device by mDNS (fall back to the last good address, then a typed address), connect, send `hello`, then stream. Reconnect with 1 s to 30 s backoff. Sampling follows the device's wanted interval so the agent can idle when the device screen is off (`welcome.interval_ms` = 0 means "pause").

### 4.5 Pairing the PC agent

The owner opens Settings > PC > Pair a PC on the device, which shows a 6-digit code for two minutes. The agent (`pc-agent pair`) sends it; if it is right the device makes a random 128-bit token, hands it over once, and keeps only a hash. The agent stores the token in its config file and sends it in `hello` from then on. Three wrong codes close the window. One PC is paired at a time, and Forget in Settings > PC removes it. The code only authorises a pairing and is not the token, because six digits would fall to an offline guess. The messages, limits and what this does and does not protect (plain WebSocket: the token can be read by someone listening on the home network) are in [../protocol/README.md](../protocol/README.md), "Pairing". Core: `core/system/pairing.c` (the window, the tries, the hash), `core/system/pclink.c` (the access level), `ui/settings_pc.c` (the screen). `full` access unlocks the settings messages of section 4.3: the agent reads and changes every non-secret setting (all the integer keys, the stocks list and the place; `core/settings_api.c`, wired into the link by `core/system/pclink.c`). Not reachable that way, by design: the Wi-Fi network and password, API keys and the token. The agent's own settings screen is not built (section 6).

## 5. Web page

**Built (v1).** `web/index.html` is one self-contained file (inline CSS and JS, about 7 KB, light and dark by the browser's setting) that edits the stocks watchlist only (add, remove, reorder), with Save and Revert; it re-reads the device every 5 s while nothing is being edited. The simulator serves it from `platform/sim/websrv_sim.c`, a small non-blocking socket server (no library, polled from the main loop, listening on `localhost:8080` only; `--web-port n` changes it, 0 turns it off). CMake compiles the page into the simulator, so it runs from any folder. The board serves the same files, compressed, from the program with `esp_http_server` (`platform/esp/web_server.c`); both route and answer requests with `core/web_service.c`. Not built: symbol search on the page, the sections below.

Static single-page app, gzip, stored in the flash data partition (about 100 to 200 KB budget, starting estimate), no external CDN so it works offline. Sections: Overview (live state, provider status), Stocks (watchlist, key, source), Place and units, Display, Pages, Assets, About. It talks only to section 4. Plain HTML, CSS and small vanilla JS; no framework or build step unless it proves necessary.

## 6. PC agent

Go, in `pc-agent/`, one program for Windows, Linux and macOS (Windows is the first target). The same code reads CPU, memory, network and disks on all three through gopsutil, and one small binary needs no runtime installed. Packages: `internal/metrics` (a `Source` that returns one `Sample`, the real one is `System`), `internal/usage` (the limits of Claude Code and Codex, and the two status pages) and `internal/link` (section 4.3 and `protocol/README.md`: hello, welcome, samples at the device's interval, ping/pong, reconnect with backoff from 1 s to 30 s). Commands: `pc-agent` runs it, `pc-agent pair` pairs with the device (section 4.5), `pc-agent unpair` forgets the pairing on this PC, `pc-agent settings` lists the device's settings and `pc-agent set key=value ...` changes them (all or nothing). The last two connect in place of a running agent, because the device keeps one PC link; the richer settings screen (a local page the agent serves, so that one link does both jobs) is still to build. Options: `--url` (default: the paired device, else `ws://localhost:8080/ws`) and `--config` (where the pairing is kept; default `desk-monitor/pc-agent.json` in the user's configuration folder, readable by that user only). The device sets the sample interval. A token is only sent to the address it was issued for, and if the device no longer accepts it the agent carries on with telemetry only and says to pair again.

Built (v1, console): CPU load, RAM, the main network adapter (most traffic since boot, so a VPN adapter does not take over when idle) and fixed drives; every sample is tested against `protocol/sys.schema.json`. Not built: CPU temperature, clock, power, GPU and ping (CPU temperature and power need a kernel driver and administrator rights on Windows; the best library for them, LibreHardwareMonitor, is .NET, so they would come from a small helper), autostart (Windows Run key, a launchd agent, a systemd user unit), the tray icon (form is open decision 6; GNOME shows no tray icons by default), finding the device without typing its address.

Build and run: `go build -o pc-agent` in `pc-agent/` (`pc-agent.exe` on Windows), then `pc-agent --url ws://<device>:8080/ws`; `go test ./...` runs the tests. Cross-compile with `GOOS=linux` or `GOOS=darwin`; those two compile, but have not been run.

## 7. Memory and storage

16 MB flash and 32 MB PSRAM (confirmed). Measured on the board with Wi-Fi and live data: the program is 2.7 MB of an 8 MB partition, about 205 KB of internal RAM stays free with the web page, a paired PC and the printer all running (lowest 203 KB) and about 11 MB of PSRAM with every page opened (lowest 8.1 MB, while a print picture was decoded). What keeps it so: LVGL's memory comes from PSRAM alone (its allocator is in `platform/esp/display.c`; a page is thousands of pieces of a few dozen bytes, and through `malloc()` they took more than 100 KB of internal RAM for good); the program's other allocations over 256 bytes and TLS's go to PSRAM; the `.bss` of `ui/` and `firmware/main/` is placed there (`linker.lf`); LVGL's draw threads have 8 KB stacks and the screen task 20 KB. The radio link's buffers stay internal: with ESP-Hosted's own PSRAM switch the SDIO send fails and the driver restarts the chip.

The budget below was written before the board arrived; the parts not built yet are still estimates, and the image cache and pack caps have to shrink to fit.

| Item | Where | Budget |
| --- | --- | --- |
| App image | flash, `factory` (or two OTA slots later) | up to 6 MB |
| Built-in fonts, icons | in app | about 660 KB |
| Web page | flash data partition | 200 KB |
| Settings, caches | NVS | under 64 KB |
| LVGL frame buffers | PSRAM | 2 x 1.7 MB (RGB888) plus rotation buffer |
| Image cache | PSRAM | 8 MB |
| SD-pack fonts, themes, layouts | PSRAM | 8 MB cap |
| Heap for TLS and JSON | PSRAM-backed | 1 to 2 MB |

Total PSRAM use about 20 MB against the 12 to 20 MB estimated free, so the two 8 MB caps stay starting values and shrink first if the budget is tight. JSON from providers is parsed in a streaming or bounded way (Yahoo charts are 13 to 28 KB): use a bounded reader that extracts the needed keys rather than building a full tree.

## 8. Testing

1. **Unit tests** (host, ctest): store and freshness, settings validation, logger levels and sinks, number formatting rules (stocks prices and percents), session-axis builder, protocol parsing against `protocol/` samples, manifest validation, time zone offset on a date.
2. **Simulator scenarios**: each page in each state (live, loading, stale, offline, missing value), driven by recorded replies and fault injection. Screenshots compared to the mockups by eye.
3. **Protocol round trip**: the agent's tests and firmware tests read the same sample files; a fake device and fake agent run against each other in CI-less local scripts.
4. **On device**: bring-up checklist in [hardware-checklist.md](hardware-checklist.md), then a soak (24 h, memory trend, reconnect after router restart and PC sleep).

## 9. Build order

| Milestone | Result | Needs hardware |
| --- | --- | --- |
| M0 Bring-up | Board boots, panel and touch work, SD mounts, Wi-Fi joins, boot log gives flash and PSRAM size | yes |
| M1 Skeleton | `platform/` HAL, store, settings, scheduler, page container with swipe and top bar, runs in simulator and on the board | partly |
| M2 Home and Weather | time, location, Open-Meteo provider, weather pictures, Home, Weather page | simulator first |
| M3 PC link (deferred, no PC yet) | System page on fake telemetry first; protocol and agent MVP later | simulator first |
| M4 Stocks | Yahoo provider, Stocks page, watchlist editing, Settings category | simulator first |

M4 status: Yahoo provider, refresh job, watchlist and refresh settings in the store, the Stocks page (list and detail, five market states), the add-stock screen and the Settings Stocks category are built and run in the simulator. Remove and reorder (the Edit stocks screen) and the loading and stale states are built too.

M3 status: the device side is done in the simulator: the real WebSocket at `ws://localhost:8080/ws` carries the protocol into the same `pclink` code as the mock agent, so the agent could be written against it. The agent (`pc-agent/`, section 6) now exists as a console program and drives the System page in the simulator with real numbers from the PC; autostart and the tray are not done. Pairing (section 4.5) is built on both sides and works end to end in the simulator; the settings messages it unlocks (`get`, `settings`, `patch`, `patched`) are built too and verified against the simulator with `pc-agent settings` and `pc-agent set`. The agent's own settings screen is not built.

M5 status: the web page's API is `core/webapi.c` (section 4.2): one pure handler, tested on the PC. v1 exposes the stocks watchlist only and has no login.

| M5 Settings and web page | all Settings categories, Wi-Fi keyboard, web page and token pairing | partly |
| M6 Assets | SD packs, Assets screens, Reload | yes |
| M7 Polish | display schedule, bedside screen, soak | yes |

Board stage 1 (2026-12): screen, touch, swiping and backlight run the real pages with sample data. Stage 2: saved settings (NVS), sleep and turning off, and the clock. Stage 3: Wi-Fi, network time with the place's zone, and live weather, stocks and flights. Stage 4: the web page, mDNS, the PC link and pairing, and the printer.

The simulator-first order let M2 to M4 proceed before the board arrived. The UI font sizes are those of [v2-guide.md](v2-guide.md), section 4.

## 10. Risks

| Risk | Effect | Mitigation |
| --- | --- | --- |
| Yahoo blocks or changes the chart endpoint | Stocks lose series, extended hours, returns | the provider interface allows another source; PC agent could fetch and push |
| TLS RAM and heap fragmentation under long uptime | crashes after days | one HTTPS session at a time, PSRAM heap, soak test, watchdog reboot with reason logged |
| SDIO shared by Wi-Fi and SD | stalls during card reads | cache what is on screen, never stream from the card |
| esp_hosted 4-bit SDIO broken on this batch (vendor note) | slower Wi-Fi only | accept 1-bit; verify throughput is enough (it is, for small JSON) |
| Window combinations (bedside, auto off, sleep) conflict | odd screen behaviour | one display state machine, tested table of combinations |
| IP geolocation wrong | wrong weather place | visible place line, one-tap switch to Manual |
| Unsecured LAN API | token sniffed | owner-only, about note, HTTPS later |

## 11. Decisions

Answered 2026-11-02:
1. **Agent direction:** the agent connects to the device (as assumed). The whole PC link is future work, with no PC to test against yet, so M3 moves to the end and the System page is built against the simulator's fake telemetry first.
2. **Simulator HTTP:** not decided. Keep it minimal and realizable; `hal_http_get` hides the choice, so it can be made when M2 starts.
3. **OTA:** not in v1. Updates are by USB flash, so the app keeps the single large slot.
4. **Secrets:** plain NVS on the board, no encryption in v1.
5. **API transport:** not decided. The minimal choice is plain HTTP with a token; revisit before M5.
6. **PC agent form:** deferred until there is a PC to build on.
7. **Fetching while the screen is off:** yes, keep fetching so data is ready on wake.
8. **Geo-IP service:** not decided; Location can start as Manual only. To be researched before M2.
9. **Language:** C (C23, `gnu23`) for `core/`, `platform/` and `ui/`. Providers are structs of function pointers. C++ may be added later for a specific part only if it clearly pays.
   - The simulator and the firmware use the same dialect (ESP-IDF 6.x defaults to `gnu23`). Checked 2026-11-02: LVGL 9.6.0 and our sources compile cleanly under `gnu23` with `-Wall -Wextra`.
   - Write new code in C23 style: `bool`/`true`/`false` as keywords (no `<stdbool.h>`), `nullptr` instead of `NULL`, `constexpr` instead of `#define` or `enum` for typed constants, `= {}` to zero-initialize, `[[nodiscard]]`/`[[maybe_unused]]`/`[[fallthrough]]` instead of `__attribute__`, `enum name : type` where the width matters, `#embed` for fonts and icons, `<stdckdint.h>` for checked arithmetic, `0b` literals and `'` digit separators for masks and timeouts.
   - Skip `auto` and `typeof` unless a macro really needs them.
   - Do not define your own `bool`, `true`, `false` or `nullptr`. If a third-party header clashes, pin that one component back with `-std=gnu17` and note why here.
