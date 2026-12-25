# Simulator

A native PC build of the dashboard UI: an SDL2 window of 1280x452 (the mouse acts as the touch screen) running the shared `core/` code on LVGL. Weather, Stocks and Flights fetch live data as on the board; the PC and the Wi-Fi are made up unless you ask for the real PC agent.

## Prerequisites

MSYS2 with the UCRT64 toolchain, plus git on the PATH (needed to fetch LVGL):

```sh
pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake \
                   mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-SDL2 mingw-w64-ucrt-x86_64-curl
```

Any other platform with a C23-capable compiler, CMake >= 3.21, Ninja and SDL2 development files should also work, but only the setup above has been tried.

## Build and run (from an MSYS2 UCRT64 shell, in the repository root)

```sh
cmake -S simulator -B build/simulator -G Ninja
cmake --build build/simulator
ctest --test-dir build/simulator --output-on-failure
./build/simulator/dash_sim.exe
```

The first configure downloads the pinned LVGL release (see `docs/versions.md`) into `build/`. No separate LVGL checkout is needed.

To build and run only the unit tests (no SDL, no LVGL, no network):

```sh
cmake -S simulator -B build/tests -G Ninja -DDASH_BUILD_SIM=OFF
cmake --build build/tests
ctest --test-dir build/tests --output-on-failure
```

### Running the exe from Windows

After linking, `copy_dlls.cmake` copies every MSYS2 DLL the exe needs (SDL2, libcurl and the libraries libcurl loads) next to `dash_sim.exe`, so double-clicking it or running it from PowerShell/cmd works without the MSYS2 shell. Only DLLs from the MSYS2 folder are copied, never Windows' own. If you copy the exe elsewhere, copy the DLLs with it.

## Using it

Swipe left and right (drag with the mouse) to change page. Drag up from the bottom edge for all pages. Drag down from the top of any page for the menu (brightness, Settings, the Focus timer, Screen off, Bedside). Tap a block on Home to open its page; the arrow in the title bar goes back. Settings are saved to `sim_settings.ini` in the folder you start the exe from, and loaded on the next start. That file also holds the printer token and the pairing once you set them up: never commit or share it. `Q` or `Esc` quits. Weather fetches live Open-Meteo data over HTTPS (libcurl, using the Windows certificate store) for the place found from the network address, or Toronto, every 20 minutes. Stocks and Flights also fetch live data (Yahoo, adsb.fi and adsbdb). Tap a day on Weather to see its hours in the chart. Hold a stock on Stocks to edit the list. The web page is served at `http://localhost:8080`. The controls window is described below.

### Controls window

A second window, "Simulator controls", opens next to the dashboard and is for testing only; the dashboard window stays exactly what the device would show. Closing the controls window leaves the dashboard running; closing the dashboard window quits. The weather section has:

- **Data source**: Live fetches Open-Meteo for the chosen place. Mock publishes a canned record and turns the fetch off.
- **Live place**: Toronto (default), Taipei, Tokyo, London, Sydney, Reykjavik, Tromso, Singapore, Dubai, Honolulu. Changing it fetches at once.
- **Mock preset**: one per kind of weather, extras at and just below their thresholds, all extras, missing values, an unknown weather code, a very long city name, and extreme temperatures. The record is republished at half the freshness limit so it stays fresh.
- **Network offline**: every HTTP request fails (live source only).

The window also switches what the made-up PC does.

### A real printer

With no `--printer-mock`, the simulator runs the printer link (`core/printer/printer_link.c`): once a Bambu printer is set up it connects to Bambu Cloud's MQTT broker over TLS (libcurl's connect-only mode, certificates checked against the Windows store) and the Printer page shows what the printer reports. To set one up, start with `--printer-setup-open` (or Settings, Printer, Set up printer), open `http://localhost:8080/printer-setup`, and enter the code from the log or the screen and the access token. The printer itself is found on the account: one printer is taken at once, with several the Settings screen lists them to tap.

The token is the value of the cookie named `token` on bambulab.com (browser developer tools, Application, Cookies). It is a long string of about 150 characters starting `AQC`. It is stored in the settings file next to the other settings, so do not commit or share that file; Settings, Printer, Remove wipes it. The connection state goes to the log (`printer link: connecting`, `online`, or why it dropped). A token that Bambu refuses is not retried until a different one is saved.

The weather presets live in `weather_presets.c`; add a function and a table row for a new one.

### The parts screen

`dash_sim.exe --parts 0` shows the shared parts of version 2 (`docs/v2-guide.md`, section 8) without any page, settings or network. The left and right arrow keys change the sheet:

| Sheet | Shows |
| --- | --- |
| 0 | Every look of a block: normal, chosen, lit, warning, the weather colours, old data, loading, the menu |
| 1 | The nine text styles, the longest words and widest numbers |
| 2, 3 | Every icon at 24 and 36 px, and at 72 px |
| 4, 5 | The charts of PC values, and the large and small price charts, also with old data |
| 6 | Rings of every size, a lit row and a warning row |
| 7 | The weather pictures, moving and still, on their block colours |
| 8, 9 | The controls of Settings and of the pull-down menu |
| 10, 11, 12 | Loading, old data next to new, messages with a button, with an icon and in the middle |
| 13 | The bedside clock |

Once a second the values move on, and on sheets 6 and 7 a block changes its look, to show that only small areas are drawn again. On exit it prints how many pixels were marked to be drawn again per second (overlapping areas count twice). `--screenshot`, `--shot-after`, `--tap`, `--drag` and `--exit-after` work as usual; `--shot-after 500` catches the first moment, before anything moved.

## Command-line options

| Option | Meaning |
| --- | --- |
| `--help` | List the options |
| `--page 0..6` | Start on that page (Home, System, Stocks, Weather, Flights, Printer, AI usage) |
| `--usage-mock n` | Made-up AI usage: 0 usual, 1 nearly full, 2 one service, 3 a limit that has reset, 4 old, 5 none, 6 one service has a problem, 7 a problem and down, 8 status not known, 9 usual with a refresh tapped. With `--pc-mock 6` the PC is gone. Without it there is none, unless a real agent sends some (`--pc-link ws`) |
| `--parts 0..13` | The parts screen instead of the dashboard: every shared part of version 2 in every look (see above) |
| `--all-pages` | Start with the all-pages screen open, over the page of `--page` |
| `--all-pages-examples n` | Adds `n` tiles that lead nowhere to the all-pages screen; with more than eight it scrolls (`--pull` drags it) |
| `--shade` | Start with the pull-down menu open (`--popup` still works) |
| `--focus run\|paused\|done` | Start with a Focus timer that runs, is paused, or is up |
| `--bedside` | Start with the bedside clock, as from the menu: it stays until a touch |
| `--pc-mock 0..7` | What the mock PC does (live, no GPU, no sensors, bad values, slow, silent, absent, hot GPU) |
| `--data-age min` | The canned weather and stocks, and the stale printer of `--printer-mock 5`, arrived this many minutes ago, for the old-data look; the page's refresh icon brings them anew |
| `--card-mock usual\|much\|none\|full` | The pretend memory card of Settings, Developer: 3.2 MB of 6 days (the default), 48 MB of 71 days, no card, or a card with no room. Only names and sizes are kept |
| `--log-dir folder` | Saves the log to this folder instead of the pretend card, as the board does to its card |
| `--settings` | Start in Settings |
| `--settings-wifi-join ssid` | Open the Wi-Fi password screen for a listed network (screenshots) |
| `--settings-wifi-other` | Open the "Another network" screen for a network that hides its name (screenshots; the fake radio accepts the name `MyHiddenNet`) |
| `--wifi-off` | The fake radio starts without a connection (it starts connected to Home-WiFi otherwise) |
| `--wifi-empty` | A scan finds no network. The password `wrongpass` is always refused |
| `--settings-city text` | Open the City screen of Settings with `text` typed and its live search started (screenshots) |
| `--tap ms x y` | A short touch at that time and window position, to check a flow without a mouse (for example open the City row, type on the keyboard, pick a chip) |
| `--longtap ms x y` | Like `--tap`, held for 0.9 s: a long press (for example a stock, to open "Edit stocks") |
| `--drag ms x y dx` | A drag that starts at that time and place and moves `dx` pixels sideways (negative is left) in about 0.25 s, for checking a swipe inside a page, without a mouse |
| `--pull ms x y dy` | The same up or down, for example `--pull 1500 640 10 200` to open the menu |
| `--stocks-edit` | Start with "Edit stocks" open (with `--page 2`) |
| `--stocks-add [text]` | Start with "Add stock" open (with `--page 2`); with text, it is typed and searched |
| `--swipe-test` | Drag with synthetic mouse events and check that it was followed: the next page and back, then the all-pages screen (opened from the bottom edge, a tile, scrolling with example tiles, closing); prints PASS or FAIL and exits 0 or 1 |
| `--settings-file path` | Settings file to use (default `sim_settings.ini`) |
| `--log-file path` | Log file (default `dash_sim.log` next to the exe, rewritten each run); logs also go to the console |
| `--debug` | Include debug-level log lines (the default) |
| `--quiet` | Leave out debug-level log lines |
| `--no-panel` | Do not open the controls window |
| `--weather-mock n` | Start with mock preset `n` (0 = first in the dropdown) |
| `--weather-place n` | Start with live place `n` (0 = Toronto) and skip the network-address lookup. Without it, Settings > Time and place > Location (Auto by default) finds the place from the network address (ipwho.is) and the weather waits for the result; any controls-window change looks again, like a Wi-Fi join |
| `--screenshot file.bmp [--shot-after ms]` | Save a 32-bit BMP of the UI, dimmed as the screen would be, after `ms` (default 1500) and exit; the controls window goes to `file.bmp.panel.bmp` |
| `--exit-after ms` | Quit after `ms` |
| `--offline` | Every HTTP request fails at once (loading, then the offline state) |
| `--offline-after ms` | Go offline `ms` after start (with a short `--weather-max-age` this shows the stale state) |
| `--weather-max-age ms` | Override how old weather may get before it counts as stale (default 30 minutes) |
| `--stocks-mock 0..8` | Canned Stocks data for the stocks in the settings: each market state (open, pre-market, after hours, overnight, closed), long numbers (put `BRK.A` and `SHOP.TO` on the list), missing values, a stock that is new on the market, a day that ends at 13:00. Turns the live fetch off, and the symbol search answers without the network too (try `SHOP`, `QWXZ`, `BAD`, or the check key on `ZZZ`); with `--offline` it says there is no connection |
| `--stock-select n` | Select that stock in the list |
| `--flights-mock 0..8` | Canned Flights data (eleven planes, none, old, a plane that leaves and returns, planes that sent little with one squawking 7700, one plane, twenty-four that move every 8 seconds, planes on top of each other, the longest texts); turns the live fetch off |
| `--printer-setup-open` | Start with the printer setup window open (its code is logged); the setup page is at `http://localhost:8080/printer-setup` |
| `--printer-mock 0..25` | Canned Printer states (printing, idle, paused, finished, failed, stale, progressing, bare minimum, changing filament, three units, back spool, no AMS, ready with six units, one warning, three warnings, seven warnings, one notice, a message Bambu has no description for, which is skipped, getting ready, paused by an empty spool with unknown amounts and no chamber sensor, printing from an AMS HT, ready with all nine units, a long sentence of Bambu's, nothing known but the state, four long spools that are low, seven warnings that go away one by one), replayed through the report parser. Without it, a printer set up in Settings connects live (see "A real printer" above) |
| `--printer-link-mock 0..6` | A canned state of the printer link for pictures of Settings, Printer and the Printer page (looking for the printer, choose from three, no printer on the account, cannot reach Bambu, sign in again, one printer, not set up); the real link does not run and nothing is saved |
| `--printer-pic file.png` | Show a PNG as the picture of the plate on the Printer page (nothing is fetched from Bambu Cloud then); without it the page fetches the picture for the job the printer reports, when a printer is set up |
| `--flight-select callsign` | Choose that plane on the Flights page |
| `--drawn` | Log every second how many pixels were redrawn, for the page and for the title bar. A developer build redraws its own readout in the title bar |
| `--settings-cat n` | Open Settings on that category: 0 Wi-Fi, 1 Display, 2 Time and place, 3 Units, 4 Home, 5 Stocks, 6 Flights, 7 Pages, 8 PC, 9 Printer, 10 About, 11 Developer |
| `--settings-picker key` | Open the two times in Settings: `disp.off_from` or `home.bed_from` |
| `--manual-time 2026-11-04T14:07` | Start with the manual clock set to that time |
| `--settings-set-time` | Open the Set time screen (needs `--manual-time` or Clock set to Manual) |
| `--web-port n` | Port of the web server (default 8080, 0 turns it off) |
| `--pc-link mock\|ws` | The PC link: the built-in mock agent (default) or the real agent over the WebSocket at `ws://localhost:8080/ws` |
| `--pair-open` | Start with the pairing window open (the code is written to the log) |

## Known limits

The simulator does not prove anything about the real device:

- It cannot measure the real frame rate (the PC is far faster than the ESP32-P4).
- It cannot measure memory use or fragmentation; LVGL here has a large heap and the PC has plenty of RAM.
- It renders 32-bit colour, not the panel's RGB888 pipeline.
- It does not reproduce the panel's 90-degree rotation (the panel is 452x1280 native, shown as 1280x452); it simply opens a 1280x452 window.
- Mouse input is a stand-in for the touch controller: no multi-touch, no touch latency or noise.
- The built-in fonts are Latin and ASCII only, so the missing-value marker is `--`, not an em dash.
- The PC link is real code on a mock transport: `mock_agent.c` sits behind `hal_pclink_t` and sends the protocol's JSON (hello, then `sys` at the interval the device asks for), which `core/system/pclink.c` parses as it will on the board. The PC section of the controls window picks what the mock does while running (Live by default): No GPU, Minimal, Bad values, Slow, Silent, or Absent, which is the PC switched off. Leaving Absent makes the agent connect again with a new handshake. The WebSocket itself is used only with `--pc-link ws`.
- The net manager runs on real worker threads (two), like the board's `net` tasks, so a slow request never freezes the window; the main loop logs a warning if it ever stalls for more than 250 ms. The cheap local jobs (time, PC link) are stepped by the main loop. The worker threads keep one libcurl handle each, so repeated requests to a host reuse the connection.
