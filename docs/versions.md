# Versions

What the board and the simulator were built and run with.

## Firmware (on the board since 2026-12-22)

- ESP-IDF v6.1, target `esp32p4`, Python 3.11.9. Chip ESP32-P4 rev v3.2, which needs esptool 5.3.0 or newer.
- LVGL 9.6.0, `espressif/esp_hosted` 2.12.9, `espressif/esp_wifi_remote` 1.6.1 and `espressif/mdns`, from the ESP component registry. The wanted versions are in the `idf_component.yml` files under `firmware/components/`, the exact ones in `firmware/dependencies.lock`.
- ESP32-C5: ESP-Hosted 2.12.9, the same version as on the P4 side. The two must match.
- Panel at 61.25 MHz (60 Hz), RGB888.

## Simulator (Windows 11 only)

- LVGL 9.6.0, pinned in `simulator/CMakeLists.txt`; keep it the same as the firmware's.
- MSYS2 UCRT64: gcc 16.2.0, cmake 4.4.5, ninja 1.13.2, SDL2 2.32.10.

## PC agent

- Go 1.27.3 or newer (`pc-agent/go.mod`).

## The board maker's repository

- https://gitee.com/Ergou-/esp32-p4xc5-aibox, seen at 8c6bc38 (2026-11-01) and 40198c9 (2026-12-22). Its root `LICENSE` is the LGPL-3 text, added 2026-12-01; the source files carry their own SPDX lines.
- Copied from it: only `components/esp_lcd_axs15260` (`.c` and `.h`, marked Apache-2.0), unchanged from 40198c9, now `platform/esp/axs15260/`. Everything else in `platform/esp/` is our own.
- Its notes on this board: the C5 link works with one data line only (four are broken on this batch), and the start-up order is C5, then ESP-Hosted, then Wi-Fi, then the SD card, whose controller is shared and must never be shut down.
