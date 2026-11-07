# Simulator

A native PC build of the dashboard UI: an SDL2 window of 1280x452 (the mouse acts as the touch screen) running the shared `core/` code on LVGL. Small stand-in providers (the clock, and fake PC telemetry for System) publish into the data store through the scheduler, as the real providers will.

## Prerequisites

MSYS2 with the UCRT64 toolchain, plus git on the PATH (needed to fetch LVGL):

```sh
pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake \
                   mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-SDL2 mingw-w64-ucrt-x86_64-curl
```

Any other platform with a C11 compiler, CMake >= 3.20, Ninja and SDL2 development files should also work, but only the setup above has been tried.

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

Swipe left and right (drag with the mouse) to change page. Drag down from the top bar to pull out the shade (brightness slider and the gear for Settings) (one real row, Time format, which cycles Auto, 24 h and 12 h). Brightness and time format are saved to `sim_settings.ini` in the folder you start the exe from, and loaded on the next start. `Q` or `Esc` quits. Weather is the first real page: it fetches live Open-Meteo data for Toronto over HTTPS (libcurl, using the Windows certificate store) every 20 minutes. Long-press the lower left zone to edit its blocks with the slot picker. The other pages are stubs: each shows its icon, its name and the state of its data record. The controls window is described below. Only Home (clock) and System (fake telemetry) have a provider, so Stocks stays on Loading.

### Controls window

A second window, "Simulator controls", opens next to the dashboard and is for testing only; the dashboard window stays exactly what the device would show. Closing the controls window leaves the dashboard running; closing the dashboard window quits. The weather section has:

- **Data source**: Live fetches Open-Meteo for the chosen place. Mock publishes a canned record and turns the fetch off.
- **Live place**: Toronto (default), Taipei, Tokyo, London, Sydney, Reykjavik, Tromso, Singapore, Dubai, Honolulu. Changing it fetches at once.
- **Mock preset**: one per glyph, extras at and just below their thresholds, all extras, missing values, an unknown weather code, a very long city name, and extreme temperatures. The record is republished at half the freshness limit so it stays fresh.
- **Network offline**: every HTTP request fails (live source only).

New controls for other data (System, Stocks, time) go in the same window as their providers appear. The presets live in `weather_presets.c`; add a function and a table row for a new one.

## Command-line options

| Option | Meaning |
| --- | --- |
| `--page 0..3` | Start on that page (Home, System, Stocks, Weather) |
| `--shade` | Start with the pull-down shade open (`--popup` still works) |
| `--settings` | Start in Settings |
| `--settings-wifi-join ssid` | Open the Wi-Fi password screen for a listed network (screenshots) |
| `--settings-wifi-other` | Open the Wi-Fi "Join other" screen for a hidden network (screenshots; the fake radio accepts the name `MyHiddenNet`) |
| `--wifi-off` | The fake radio starts without a connection (it starts connected to Home-WiFi otherwise) |
| `--settings-city text` | Open Settings > Time & place > City search with `text` typed and its live search started (screenshots) |
| `--tap ms x y` | A short touch at that time and window position, up to 8 times, to check a flow without a mouse (for example open the City row, type on the keyboard, pick a chip) |
| `--longtap ms x y` | Like `--tap`, held for 0.9 s: a long press (for example a Stocks row, to enter edit mode) |
| `--stocks-edit` | Open the Stocks page in edit mode |
| `--stocks-add [text]` | Open the Add stock screen; with text, it is typed and searched |
| `--swipe-test` | Drag left and right with synthetic mouse events and check the page followed; prints PASS or FAIL and exits 0 or 1 |
| `--settings-file path` | Settings file to use (default `sim_settings.ini`) |
| `--log-file path` | Log file (default `dash_sim.log` next to the exe, rewritten each run); logs also go to the console |
| `--debug` | Include debug-level log lines (the default) |
| `--quiet` | Leave out debug-level log lines |
| `--no-panel` | Do not open the controls window |
| `--weather-mock n` | Start with mock preset `n` (0 = first in the dropdown) |
| `--weather-place n` | Start with live place `n` (0 = Toronto) and skip the network-address lookup. Without it, Settings > Time & place > Location (Auto by default) finds the place from the network address (ipwho.is) and the weather waits for the result; any controls-window change looks again, like a Wi-Fi join |
| `--screenshot file.bmp [--shot-after ms]` | Save a 32-bit BMP of the UI after `ms` (default 1500) and exit; the controls window goes to `file.bmp.panel.bmp` |
| `--exit-after ms` | Quit after `ms` |
| `--offline` | Every HTTP request fails at once (loading, then the offline state) |
| `--offline-after ms` | Go offline `ms` after start (with a short `--weather-max-age` this shows the stale state) |
| `--weather-max-age ms` | Override how old weather may get before it counts as stale (default 30 minutes) |
| `--weather-edit row col` | Start the Weather page in edit mode with that slot selected (row 0..2, column 0..3) |

## Known limits

The simulator does not prove anything about the real device:

- It cannot measure the real frame rate (the PC is far faster than the ESP32-P4).
- It cannot measure memory use or fragmentation; LVGL here has a large heap and the PC has plenty of RAM.
- It renders 32-bit colour, not the panel's RGB888 pipeline.
- It does not reproduce the panel's 90-degree rotation (the panel is 452x1280 native, shown as 1280x452); it simply opens a 1280x452 window.
- Mouse input is a stand-in for the touch controller: no multi-touch, no touch latency or noise.
- The "missing value" marker is an em dash only if the font has the glyph. LVGL's built-in Montserrat fonts do not, so `--` is shown. A real em dash needs a custom font.
- The PC link is real code on a mock transport: `mock_agent.c` sits behind `hal_pclink_t` and sends the protocol's JSON (hello, then `sys` at the interval the device asks for), which `core/system/pclink.c` parses as it will on the board. The PC section of the controls window picks what the mock does while running (Live by default): No GPU, Minimal, Bad values, Slow, Silent, or Absent, which is the PC switched off. Leaving Absent makes the agent connect again with a new handshake. The WebSocket itself is not exercised.
- The scheduler runs from the main loop (the simulator has no task support in its HAL), so the board's separate `net` task is not exercised.
