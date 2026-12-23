# smart-dashboard

A standalone touch desk dashboard on an ESP32-P4 board with a 6.2" 1280×452 screen. It shows the time, weather, a stock watchlist, aircraft overhead and PC telemetry (CPU, GPU, RAM, network), with themes and layouts loaded from a microSD card.

**Status:** the Home, System, Stocks, Weather, Flights and Printer pages and Settings run in the PC simulator, with host unit tests for the core logic, and on the board: screen, touch, swiping, backlight, saved settings, sleep, Wi-Fi, network time, live weather, stocks and flights, the web page at `http://dashboard.local`, the PC link and pairing, and the printer.

## Parts

| Folder | Purpose | State |
| --- | --- | --- |
| `core/` | Portable logic in C23: settings, records and freshness, providers and fetch jobs (weather, stocks, flights, place), PC link and pairing, formatting. No LVGL; talks to the platform only through `platform/hal.h` | working: tests pass |
| `platform/` | Platform interfaces (`hal.h`) and the simulator (`sim/`) and board (`esp/`: screen, touch, backlight, tasks) implementations | started |
| `ui/` | LVGL UI: shell with title bar, swipe pages, pull-down menu, the seven pages and Settings; generated fonts and icons in `ui/assets/` | working in the simulator and on the board |
| `firmware/` | ESP-IDF project: builds `core/`, `ui/` and the web page for the board | runs on the board |
| `simulator/` | PC simulator (SDL) that runs `core/` and `ui/`, with live weather, stocks and flights | working, see [simulator/README.md](simulator/README.md) |
| `pc-agent/` | PC agent in Go (Windows first, Linux and macOS compile) that sends telemetry and, once paired, edits settings | console version works, see [pc-agent/README.md](pc-agent/README.md) |
| `web/` | The web page the device serves: edits the stock watchlist | working in the simulator |
| `ui-design/` | EEZ Studio project and export notes | empty |
| `sdcard/` | Asset pack; its contents are copied to the SD card root | empty |
| `protocol/` | PC link protocol: spec, JSON schema and sample messages for the firmware and agent tests | working: the simulator and the agent speak it over a WebSocket |
| `docs/` | Design, [version 2 guide](docs/v2-guide.md), architecture, versions and hardware notes | started |

## Data sources

- Planes: [adsb.fi](https://adsb.fi) open data, for personal, non-commercial use; routes and airlines: [adsbdb](https://www.adsbdb.com)
- Weather: [Open-Meteo](https://open-meteo.com), CC BY 4.0
- Stocks: Yahoo Finance's chart service

## Version

The version is one line, `MAJOR.MINOR.PATCH`, in the `VERSION` file at this folder's root. CMake turns it into `version.h` (`DASH_VERSION`), which the simulator and the firmware share. It shows on Settings > About, goes out in the PC-link `welcome` message and is written to the log at start. Change the number there and rebuild; nothing else holds a copy. A dev or hotfix build adds text with `-DDASH_VERSION_SUFFIX=-dev` at configure time (`DASH_VERSION` then reads `0.1.0-dev`); the file and the numeric macros stay plain, so version checks ignore the suffix.

## Hardware

- Board: ESP32-P4 AIBox (ESP32-P4 + ESP32-C5 for Wi-Fi), schematic "Esp32p4-Aibox" V1.0
- Screen: HL062CTIPS-M, AXS15260D driver, MIPI-DSI, 452×1280 native, used rotated to 1280×452
- Storage: microSD (FAT32, label `DASHBOARD`)

Details and open questions: [docs/hardware-checklist.md](docs/hardware-checklist.md).

## Toolchain

ESP-IDF v6.1, target `esp32p4`. Exact versions and the vendor baseline are recorded in [docs/versions.md](docs/versions.md).

## Build and flash the board

In a terminal with the ESP-IDF 6.1 environment, with the board's "Serial" USB-C port connected:

```
cd firmware
idf.py build
idf.py -p <port> flash monitor
```

The first build downloads LVGL 9.6.0 into `firmware/managed_components/`; `firmware/dependencies.lock` pins it.

**Measuring build** (made-up touches, timings, pictures of the screen over the serial port; the commands are listed at the top of `firmware/main/bench.c`), in a build folder of its own:

```
idf.py -B build/bench -D SDKCONFIG=build/bench/sdkconfig -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.bench" build
idf.py -B build/bench -p <port> flash
```

It shows made-up data over a made-up radio. For a measuring build on the real network add `;sdkconfig.live` to `SDKCONFIG_DEFAULTS` (in another build folder); the commands that write test data into the saved settings are then left out.

## Vendor baseline

The board code is our own, except the panel driver in `platform/esp/axs15260/`, copied unchanged from the board maker's repository on Gitee (each file marked Apache-2.0). Which commit is recorded in [docs/versions.md](docs/versions.md).

## Secrets

Never commit Wi-Fi passwords, tokens or shared keys. Use NVS or local, ignored files.
