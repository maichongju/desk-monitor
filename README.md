# smart-dashboard

A standalone touch desk dashboard on an ESP32-P4 board with a 6.2" 1280×452 screen. It shows PC telemetry (CPU, GPU, RAM, network), time and weather, with themes and layouts loaded from a microSD card.

**Status:** Home, Weather, Stocks and System pages and most of Settings run in the PC simulator (core logic has host unit tests). The board is not in hand, so nothing has been built or tested on it yet.

## Parts

| Folder | Purpose | State |
| --- | --- | --- |
| `core/` | Portable logic in plain C: PC telemetry state, records and freshness, settings, formatting. No LVGL; talks to the platform only through `platform/hal.h` | started: tests pass |
| `platform/` | Platform interfaces (`hal.h`) and the simulator implementation (`sim/`); the ESP-IDF implementation comes with the firmware | started |
| `ui/` | LVGL UI: shell with top bar, swipe pages, pull-down shade (brightness, Settings) and Settings entry (pages are placeholders) | started |
| `firmware/` | ESP-IDF project: board glue, display, network, storage, settings | empty |
| `simulator/` | PC simulator (SDL) that runs `core/` and `ui/` | working: fake telemetry demo, see [simulator/README.md](simulator/README.md) |
| `pc-agent/` | PC agent in Go (Windows first, Linux and macOS compile) that sends telemetry | console version works |
| `ui-design/` | EEZ Studio project and export notes | empty |
| `sdcard/` | Asset pack; its contents are copied to the SD card root | empty |
| `protocol/` | PC link protocol: spec, JSON schema and sample messages for the firmware and agent tests | spec written; not implemented (the simulator uses mock telemetry) |
| `docs/` | Versions, hardware notes, test results, recovery steps | started |

## Version

The version is one line, `MAJOR.MINOR.PATCH`, in the `VERSION` file at this folder's root. CMake turns it into `version.h` (`DASH_VERSION`), which the simulator and the firmware share. It shows on Settings > About, goes out in the PC-link `welcome` message and is written to the log at start. Change the number there and rebuild; nothing else holds a copy. A dev or hotfix build adds text with `-DDASH_VERSION_SUFFIX=-dev` at configure time (`DASH_VERSION` then reads `0.1.0-dev`); the file and the numeric macros stay plain, so version checks ignore the suffix.

## Hardware

- Board: ESP32-P4 AIBox (ESP32-P4 + ESP32-C5 for Wi-Fi), schematic "Esp32p4-Aibox" V1.0
- Screen: HL062CTIPS-M, AXS15260D driver, MIPI-DSI, 452×1280 native, used rotated to 1280×452
- Storage: microSD (FAT32, label `DASHBOARD`)

Details and open questions: [docs/hardware-checklist.md](docs/hardware-checklist.md).

## Toolchain

ESP-IDF v6.1, target `esp32p4`. Exact versions and the vendor baseline are recorded in [docs/versions.md](docs/versions.md).

## Vendor baseline

The firmware starts from the vendor's board support (Gitee, no licence file). Bring-up happens in a separate clone of the vendor repo first; code is copied into `firmware/` at a pinned commit afterwards, recorded in [docs/versions.md](docs/versions.md).

## Secrets

Never commit Wi-Fi passwords, tokens or shared keys. Use NVS or local, ignored files.
