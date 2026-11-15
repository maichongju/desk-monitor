# Printer page (draft 1)

Status: draft for review, written 2026-11-14. Milestones 1 and 3 (section 8) are built in the simulator: the record, the report parser, the Printer page and canned states (`--printer-mock 0..7`), and the token-paste setup (setup window with a QR code and a 6-digit code, a separate setup page, the credentials stored on the device). The MQTT link (milestone 2) is built in the simulator too and was run against a real P2S on 2026-11-15 (section 2.3). The email-code sign-in and the board's TLS are not built. It adds a Bambu Lab 3D printer status page that gets its data from Bambu Cloud. It follows [design.md](design.md) for look and rules and [architecture.md](architecture.md) for structure. Items under "Open questions" need an answer before the milestone that depends on them.

## 1. Goal and scope

A new swipeable **Printer** page shows live status of the owner's Bambu Lab printer: print state, progress, time left, layers, nozzle, bed and chamber temperatures, AMS filament and errors.

- **Read-only.** The device never starts, pauses or stops a print and never moves the printer. The only message it sends is the request for a full status snapshot.
- **Cloud only.** The owner will not enable the printer's LAN mode, because that turns off its cloud features. LAN support is out of scope.
- **One printer** in v1.
- **Page only.** No Home card in v1 (see open questions).
- Inspired by the open-source BambuHelper project (github.com/Keralots/BambuHelper, MIT). Nothing is copied; the protocol facts below were read from its source and from the printer's cloud behaviour.

Not in scope: camera, print history, plate preview image, smart-plug energy, notifications, multiple printers, chamber-light control.

## 2. How the data arrives

The device owns the connection, like every other provider, so the page works with the PC off.

```
 Device ---- HTTPS ----> Bambu account API   sign-in, printer list (once, at setup)
 Device ---- MQTT/TLS --> Bambu cloud broker  status stream (always, while Wi-Fi is up)
```

### 2.1 Status stream

| Item | Value |
| --- | --- |
| Broker | `us.mqtt.bambulab.com:8883`; accounts in China use `cn.mqtt.bambulab.com` |
| TLS | verified against the CA bundle, no insecure fallback |
| MQTT user | `u_<uid>`. Bambu's token is opaque, so the account number comes from `GET /v1/design-user-service/my/preference` (field `uid`), asked once and kept with the token. An older JWT-style token that carries it is read directly |
| MQTT password | the access token |
| Subscribe | `device/<serial>/report`, QoS 0 |
| Request | `device/<serial>/request` with `{"pushing":{"sequence_id":"<n>","command":"pushall","version":1,"push_target":1}}` |
| Keepalive | 30 s |
| Serial | 15 characters, upper case; the topics are case sensitive |

Rules:
- After connecting, send one `pushall`. The printer answers with its full state; later messages carry only the fields that changed, so the parser **merges deltas into the record** and never replaces it.
- If nothing arrives for a while, send `pushall` again (starting value 60 s, then back off), and mark the record stale.
- Reconnect with back-off after a drop. A refused login (bad or expired token) is not retried; it shows "sign in again".
- Fetching continues while the screen is off (settled in architecture.md).

### 2.2 Fields used

All sit under the `print` object of a report.

| Shows | Field | Note |
| --- | --- | --- |
| State | `gcode_state` | idle, prepare, running, pause, finish, failed |
| Progress | `mc_percent` | 0 to 100 |
| Time left | `mc_remaining_time` | minutes |
| Layer | `layer_num`, `total_layer_num` | |
| File | `subtask_name` | |
| Door | `stat` | hex string; bit `0x00800000` set means the door is open. P2S and H2 report it this way, so it is parsed as a 64-bit hex value. Optional icon |
| Nozzle | `nozzle_temper`, `nozzle_target_temper` | |
| Bed | `bed_temper`, `bed_target_temper` | |
| Chamber | `chamber_temper`, or `ctc.info.temp` / `device.ctc.info.temp` on H2 | try each in turn; a printer with no chamber sensor shows nothing |
| Fans | `cooling_fan_speed`, `heatbreak_fan_speed`, `big_fan1_speed` | optional, see layout |
| Errors | `print_error`, `hms` | codes shown as a short number; text lookup is later |
| AMS | `ams.ams[].tray[]` (`tray_color`, `remain`, `tray_type`) | colour dots and remaining percent |
| Signal | `wifi_signal` | optional |

Values the printer sends as strings (some temperatures, `remain`) are parsed with the same tolerant number reader on both forms. A missing field stays `valid=false`, never 0 (design principle 3).

### 2.3 As built (milestone 2)

`core/printer/printer_link.c` is a scheduler job (every 200 ms) over `hal_tls_t` and `hal_http_t`; tested with a fake network in `test_printer_link` and `test_mqtt`.

- **Finding the printer.** Setup saves only the token. The link first asks for the account number (`/v1/design-user-service/my/preference`), then for the device list (`GET /v1/iot-service/api/user/bind`, fields `dev_id`, `name`, `dev_product_name`, `online`). One printer is taken at once and its serial and name are saved with the token. Several: state CHOOSE, the list is published (`STORE_PRINTER_LINK`) and the Settings screen lists them; `printer_link_choose(index)` picks one. None: NO_PRINTER. Bambu or the network unreachable: UNREACHABLE. Both of those wait 30 s, doubling to 5 min, and `printer_link_retry()` (the Try again button) asks at once. A different token saved while waiting is tried at once. The names are cut to printable ASCII (the fonts have no more).
- **Start.** Load the saved printer. No printer: state OFF. A JWT token whose own expiry has passed: REFUSED, nothing is sent. No account number yet: one GET of the preference call, then it is saved with the token. A 401 or 403 there is REFUSED.
- **Connect.** TLS to the broker, CONNECT with user `u_<uid>` and the token as password (client id `dash-` and 8 hex digits, keep-alive 30 s), then SUBSCRIBE to `device/<serial>/report`, then one `pushall` once the SUBACK arrives. Return codes 4 and 5 are REFUSED. REFUSED is final until a different token is saved (checked by a hash of the token each run); everything else drops to DOWN and the scheduler's back-off (30 s, doubling to 15 min) spaces the retries.
- **Online.** Each report on the report topic is merged into the link's own record by `bambu_report_apply` and published to the store as SRC_LIVE. A `pushall` goes out every 45 s (the printer sends deltas only, so this keeps the record complete and under the 90 s freshness limit), a ping every 15 s of silence on our side, and 150 s without hearing anything means reconnect. A message over about 32 KB is skipped, not parsed, and logged.
- **The token** is only in the stack buffers that build the request header and CONNECT, cleared after use; it is never logged. The simulator's `hal_tls` and `hal_http` verify certificates against the Windows store.
- **Screens:** Settings, Printer shows the link state (looking, choose, no printer, cannot reach Bambu, sign in again, or the set-up row with the name, the serial as `22E8***0001` and the day it was set up). The Printer page shows the same news when there is nothing to show, and "Sign in again" instead of old data when the token is refused. `--printer-link-mock 0..6` in the simulator shows each. **Not built:** a button on the Printer page that opens Settings, Printer; the link does not pause while Wi-Fi is down.

**Checked against a real P2S on 2026-11-15** (a PC probe, then the simulator): the token works as a Bearer token on `api.bambulab.com` and as the MQTT password on `us.mqtt.bambulab.com:8883`; Bambu's edge accepted `User-Agent: SmartDashboard/0.1` from a home PC; the preference call returns `uid`; one `pushall` answers with about 100 fields in a few messages. The P2S sends `device.extruder.info[].snow` (65535 while no spool is selected), `fan_gear`, `humidity_raw` for the AMS, `task_id` as a 10-digit number and `plate_idx`; `gcode_file` is not in the `plate_N` form. The plate picture was fetched for the real job with the opaque token.

## 3. Signing in

The aim is the easiest path with no password stored.

### 3.1 Flow (email code, phone as the keyboard)

1. In Settings the owner taps **Set up printer**. The device opens a time-limited setup window (10 minutes) and shows a **QR code** and a **6-digit code**.
2. The phone scans the QR code. It opens the device's own page `http://<device-ip>/printer-setup`. The page asks for the 6-digit code (the same pairing idea as the PC agent, so a stranger on the Wi-Fi cannot use the window).
3. The page asks for the Bambu **account email** and the **region** (Europe/Americas or China). The device calls Bambu to mail a code: `POST /v1/user-service/user/sendemail/code` with `{"email":..., "type":"codeLogin"}`.
4. The owner types the emailed 6-digit code. The device calls `POST /v1/user-service/user/login` with `{"account":..., "code":...}`. A reply with `accessToken` means success.
5. The device fetches the printer list (`GET /v1/iot-service/api/user/bind`) and the page shows the printers by name. The owner taps one; the device stores the serial.
6. The device stores token, user id, serial and region, connects, and shows "Connected".

Accounts with an authenticator app (two-factor) get a `loginType: "tfa"` reply with a `tfaKey`. That needs one extra call to the website host with a CSRF cookie (`GET bambulab.com/api/csrf`, then `POST bambulab.com/api/sign-in/tfa` with the CSRF value echoed in a header). It is a **second step**, added after the email-code path works.

### 3.2 Fallback: paste a token

If sign-in is blocked or the account cannot use it, the same setup page has **Paste an access token**. The owner copies the `token` cookie from bambulab.com (browser developer tools, Cookies). The serial number is not typed: the device asks Bambu for the printers on the account (section 2.3). The `token` cookie is one opaque string of about 150 characters starting `AQC` (not the `eyJ` JWT earlier notes assumed; seen 2026-11-15). The cookie list also holds `refreshToken` and `expiresIn` (7776000 s, 90 days). A truncated token connects and then fails, so the page checks the length and the characters before saving. The cookie is HttpOnly: copy it from the developer tools, not from a script.

### 3.2.1 As built (milestone 3)

- The setup page is its own page, `web/printer-setup.html`, served at `/printer-setup`. The watchlist page and its API are unchanged. The simulator's server serves it from `websrv_add_page`; the board's server will need the same route.
- The API is `GET /api/printer/status` and `POST /api/printer/setup` (`core/printer/printer_setup_api.c`). The status never carries the token, the user id or the code. A wrong code costs a try; a bad token or serial does not. After the third wrong code the window closes.
- The window lasts 10 minutes (`PRINTER_SETUP_WINDOW_MS`). The QR code and the address are shown on Settings, Printer (`ui/printer_setup_page.c`); the address text is made by the host, because only it knows the device's address.
- The token is stored in chunks of 63 characters under `pr.t0`, `pr.t1`, ... (a stored text value is limited to 63). Removing the printer overwrites every chunk. A token is 60 to 1200 characters of letters, digits, `-`, `_` (and dots for a JWT, which must then have three parts), or the device refuses it as `bad_token`. The account number is not needed at setup: `user` stays empty and the printer link fetches it the first time it connects (section 2.3).
- The QR widget needs `LV_USE_QRCODE` in the LVGL configuration (the simulator's `lv_conf.h` has it; the board's configuration will need it too).

### 3.3 Rules

- **No password is ever sent to or stored on the device.** Only the emailed code is typed.
- **Honest identity.** Requests to Bambu use a plain client name, never a browser User-Agent. A probe from a PC on 2026-11-14 with a plain User-Agent and fake credentials got Bambu's normal JSON error (HTTP 400, "Incorrect account or password"), not a Cloudflare block; the board's address and TLS handshake may be scored differently, so this must be re-checked on the device.
- **A block is shown, not worked around.** If the answer is an HTTP 403 or 429 with no JSON error (Bambu's edge answered, not the account service), the page says "Bambu blocked this request, try again later or paste a token". It does not retry with disguised headers.
- **Sign-in over plain HTTP.** The setup page runs over HTTP on the home network, so the email and the emailed code cross the LAN unencrypted. The code is single-use and the token is never shown back. This is the same limit as the rest of the web page; HTTPS stays an open question in architecture.md.
- **Token expiry.** The token lasts about 3 months. On a refused login the Printer page shows "Sign in again" and Settings shows the date it was saved. No silent renewal in v1.
- **Storage.** Token, user id and serial are stored in NVS in plain, like the other secrets. The web API and the PC agent can say a token exists but never return it.
- The setup window closes on success, on timeout, or when the owner cancels on the screen.

## 4. Names and structure

Names follow the project naming rule: named for the job, one name for file, symbols, macros, guard, CMake target and test.

| Piece | Name | Notes |
| --- | --- | --- |
| Folder | `core/printer/` | may include `base/` and `settings` |
| Record, merge, freshness | `printer` | `printer.c/.h`, `printer_*`, `PRINTER_*` |
| Report parser (JSON deltas into the record) | `bambu_report` | provider-named, like `yahoo` |
| Sign-in state machine | `bambu_login` | email code, token paste, printer list |
| Stream session (connect, subscribe, pushall, stale, back-off) | `printer_link` | polled by the scheduler, never blocks |
| MQTT packets | `mqtt` | `core/printer/mqtt.c/.h`: builds CONNECT, SUBSCRIBE, PUBLISH, PINGREQ and cuts the byte stream into packets (QoS 0 only) |
| TLS connection | `hal_tls` | open, recv, send, close; `hal_sim_tls` uses libcurl's connect-only mode, the board will use esp-tls |
| HTTP POST | extend `hal_http` | add `method`, `body`, `body_len` to `hal_http_req_t`; GET stays as is. Needed for the login calls; a response header reader is needed for the CSRF cookie in the two-factor step |
| Page | `ui/printer_page.c/.h` | view-model read, no network code |
| Setup screen with QR | `ui/printer_setup_screen.c/.h` | uses LVGL's QR widget |
| Web API | `core/webapi` additions | `/api/printer/login/*`, `/api/printer/status` (no secrets) |

`printer` joins the store as a record with the usual header (`updated_ms`, `max_age_ms`, `src`, `version`). `max_age_ms` starts at 90 s, so a dead stream turns stale quickly. The last record is cached to flash with the other caches so a restart shows stale-but-real data.

### 4.1 Threading

The MQTT client runs on the net task. It writes into a private copy of the record and publishes it with one pointer swap, per the single-writer rule. The UI polls `version`. Sign-in calls block, so they run in the net task or a worker, never the UI task.

### 4.2 Simulator

The simulator needs the same code path testable without a printer or an account. `hal_sim_mqtt` replays recorded report files from `core/tests/data/` (a `pushall` snapshot, then deltas: print start, progress, a pause, a failure, an HMS error). The sign-in calls are tested with canned HTTP replies, including the Cloudflare-style block page.

## 5. Page layout (1280x452)

The Printer page is built from `docs/mockups/printer.html` (built 2026-11-14). It follows the 20 px floor and "icon over word", flat and calm, in the style of the Weather and Stocks pages.

- **Left:** the space for a picture of the plate being printed (230 x 230), and under it three quiet facts: speed, nozzle size, part fan. The picture is the plate of the current job (see below); when it is not there the space stays empty.
- **Right, title row:** the file name, and on its right the stage ("Changing filament"), or the error code and "Door open" when there are any.
- **Right, the answer:** while a print is under way, the percent (112 px light) with the time left and its clock time ("done at 12:04", "tomorrow ..." past midnight) and the layer; a wide bar under it. FAILED, READY or DONE in the same place otherwise.
- **Right, the machine:** nozzle, bed, chamber (and the humidity of the unit shown) as a row; a temperature below its target is amber. Under it the spools of **one** unit: an AMS (four slots), an AMS HT (one) or the back spool. The unit feeding the printer is shown, its spool outlined teal and marked "In use"; with more than one unit a pager ("1/2") appears and a tap steps to the next, going back after 15 seconds. A Bambu spool (RFID tag read) has the Bambu mark before its material.
- **Idle with more than one unit:** every unit gets its own row (A to D with humidity, the AMS HT units together, then the back spool) and the temperatures move to the left.

Record additions for this page, read the way BambuHelper reads them (checked against its source): `stage` (`stg_cur`, Bambu Studio's stage ids); `speed` (`spd_lvl`); `fan` (the part fan is the lowest byte of `fan_gear`, a PWM 0 to 255; the older `cooling_fan_speed`, 0 to 15, only when `fan_gear` has never been seen); `nozzle_mm100`; the tray feeding the printer (`device.extruder.info[].snow`: unit id in the high byte, slot in the low bits, 254 the back spool, 255 none; it follows the feeder on multi-colour prints, so it wins over `ams.tray_now`, which is only the fallback; BambuHelper warns `tray_now` is unreliable on dual-nozzle printers); per-unit `humidity_raw` (a percent, 0 meaning not measured; the older `humidity` is a level 1 to 5, not shown); the AMS HT trays (unit ids 128 to 131); the back spool (`vt_tray`); per tray the name (`tray_sub_brands`, else the type) and `bambu` (`tray_uuid` not all zeros).

**Plate picture (built in the simulator: `core/printer/plate_pic.c`).** BambuHelper's way: the printer's reports carry `task_id` and `plate_idx` (or `plate_N` in `gcode_file`); one call `GET /v1/iot-service/api/user/task/<task_id>` with the token answers with `context.plates[]`, and the entry whose `index` is the plate being printed has `thumbnail.url`, an https link to the PNG. That is downloaded without the token (capped at 256 KB) and kept until the job changes. A print from the SD card (`task_id` empty or "0") has no picture. Any failed step leaves the space empty and backs the job off. LVGL decodes the PNG (LodePNG, with a 4 MB image cache in the simulator) and scales it into the 230 px square; it is dimmed while nothing is printing. Tested with a fake network in `test_plate_pic`. **Never run against the real cloud.** The board's LVGL configuration still has to enable LodePNG and a cache of this size, and it is not checked that Cloudflare lets the board's task call through (BambuHelper uses the same host).

**Still not checked on a real P2S:** that a P2S sends `snow` at all, and the exact `tray_now` and `snow` value for an AMS HT (a 128 + n unit id is assumed).

States the page must show (design.md section 5):

| State | What shows |
| --- | --- |
| Not set up | a printer icon and "Set up printer", tapping opens the setup screen |
| Connecting | the last record dimmed, or a spinner if there is none |
| Idle | cool temperatures and "Ready" icon; progress ring empty |
| Printing | everything above live |
| Paused | ring kept, pause icon |
| Finished | full ring, check icon, last file name; stays until the next state change |
| Failed | the error badge and number, red used only here |
| Stale or offline | values dimmed and marked, with age; "Wi-Fi off" if the device is offline |
| Sign-in needed | "Sign in again", tapping opens the setup screen |

## 6. Settings

Settings gets one **Printer** row: shows the printer name and connection state, with **Set up printer** and **Remove printer** (wipes token and serial). Region is chosen on the setup page. Nothing else is configurable in v1.

## 7. Tests

- `test_printer`: delta merge, missing versus zero, freshness.
- `test_bambu_report`: parsing real captured messages, including the H2 chamber path, string versus number fields and an AMS with an empty slot.
- `test_bambu_login`: each reply shape (code mailed, token returned, two-factor demanded, wrong code, Cloudflare block), and the token-paste checks.
- `test_printer_link`: connect, `pushall` on connect and on stale, back-off, refused login stops retrying.
- Web API tests for the setup window (timeout, wrong 6-digit code, no secret in any reply).

Recorded messages must not contain the owner's serial, user id or file names; sample files are anonymised before they go in the repo.

## 8. Milestones

1. **Record and parser** with recorded samples, plus the Printer page in the simulator (replayed data). No network.
2. **TLS HAL and `printer_link`.** Built in the simulator and run against a real P2S (section 2.3). The board's `hal_tls` (esp-tls) is still to do.
3. **Token paste** setup path and storage, because it needs no Bambu login.
4. **Email-code sign-in** and the QR setup screen.
5. **Two-factor** sign-in.

Milestones 1, 2, 3 and 4 can be finished in the simulator; the board's TLS, memory and block checks wait for the board.

## 9. Open questions

1. ~~Which printer model?~~ Answered 2026-11-14: a **Bambu Lab P2S** (serial starts with `22E`). BambuHelper's guide calls the P2S cloud-only, which matches the owner's choice. Still to confirm from a real report dump: whether the P2S sends a chamber temperature at all (the chamber row stays hidden if it does not) and its exact AMS fields. The parser is built against the P2S first and keeps the H2 paths as a fallback.
2. Does Bambu's firewall accept the board's requests the way it accepted the PC probe? Checked on the board only.
3. A small printer card on Home while a print runs, or only the page? The owner chose the page; a Home card is left out of v1.
4. Is the setup window's 6-digit code enough protection for sending an email and a code over plain HTTP, or does this wait for HTTPS?
5. Memory: a TLS session plus a 16 KB report buffer on top of the existing HTTPS fetches. Check against the PSRAM budget on the board.
6. Does this change what the PC agent's pairing may show or edit (printer connection state, never the token)?
