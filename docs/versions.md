# Versions (baseline notes, 2026-11-01)

## Vendor repo
- URL: https://gitee.com/Ergou-/esp32-p4xc5-aibox
- Cloned at: main @ 8c6bc38 (default panel switched to ST7701 2.1")
- No LICENSE file at that commit. Seen 2026-12-22 at 40198c9: a root `LICENSE` with the LGPL-3 text (added 2026-12-01); source files carry their own SPDX lines.
- Copied into this repository: `components/esp_lcd_axs15260` driver (`.c`, `.h`, marked Apache-2.0), unchanged from 40198c9, now `platform/esp/axs15260/`. Everything else in `platform/esp/` is our own.

## From main/idf_component.yml
- espressif/esp_hosted 2.12.9
- espressif/esp_wifi_remote 1.6.1

## Verified in source (not on hardware)
- partitions.csv: nvs 0x6000, phy_init 0x1000, factory 6M, assets FAT 0x7F0000 (offsets auto)
- Panel Kconfig choice APP_PANEL_MODEL; AXS15260_6_2IN is the default choice in Kconfig.projbuild,
  described as 452x1280 native, Windows 1280x452, needs 90 deg rotation
- sd_scanner.c: SDMMC slot 0, 4-bit mode

## To verify
- chip revision, IDF exact version, LVGL version, dependencies.lock contents

## Read from vendor README/sdkconfig (2026-11-01, still not tested on our hardware)
- Chip: ESP32-P4 v3.x ("P4X"); this batch is v3.2 (ECO7). Needs esptool >= 5.3.0 / 4.12.0 (ROM flash-after-reset bug).
- sdkconfig.defaults: REV_MIN_300=y, CPU 400 MHz, flash 16MB, PSRAM 200 MHz (PSRAM size not stated)
- IDF: README says built/verified with 6.1 (2026-10-07); main/idf_component.yml comment still says 5.5.5 (stale)
- No dependencies.lock committed in the vendor repo -> capture ours after the first successful build
- C5 link: SDMMC slot 1, runtime 40 MHz 1-bit (D1=IO15 is the interrupt line); first-flash is 1-bit 10 MHz
  - 4-bit broken on this batch: suspect P4 IO16/IO17 <-> C5 GPIO14/GPIO13 (D2/D3) wiring
- SD: SDMMC slot 0, IO39-44, powered by on-chip LDO4, 4-bit
- AXS15260D 6.2": 452x1280 native, RGB888, PPA 90 deg rotate to 1280x452; touch I2C1 addr 0x3B, INT GPIO27
- I2C1 (IO28/29) shared by AXP2101 (0x34, IRQ IO6) and touch; I2C0 (IO7/8) SC7A20 + ES8389
- Init order is fixed: C5 first-flash -> esp_hosted_init -> wifi -> SD mount (never call global sdmmc_host_deinit)
- AGENTS.md in the vendor repo is their own agent rules (mentions an unrelated GX610 panel); not applied here

## Hardware docs (downloaded 2026-11-01)
- ESP32P4-DevBoard_Schematic_2026-07-14.pdf (10 pages, "Esp32p4-Aibox" V1.0)
- Screen_HL062CTIPS-M.pdf (19 pages, REV 01) - see hardware-checklist.md

## Toolchain used (2026-11-01)
- ESP-IDF v6.1 (git tag v6.1, shallow clone with submodules), target esp32p4
- `idf.py --version` -> ESP-IDF v6.1
- Python 3.11.9 (vendor README used 3.13), git 2.56

## Firmware (2026-12-22, built and run on the board)
- ESP-IDF v6.1, ESP32-P4 rev v3.2
- LVGL 9.6.0 from the ESP component registry (`lvgl/lvgl`), pinned in `firmware/components/dash_ui/idf_component.yml` and `firmware/dependencies.lock`; no other downloaded components
- Panel at 61.25 MHz (60 Hz), RGB888

## PC simulator toolchain (2026-11-01)
- LVGL v9.6.0 (pinned by exact tag via CMake FetchContent in simulator/CMakeLists.txt; the firmware uses the same version)
- MSYS2 UCRT64: gcc 16.2.0, cmake 4.4.5, ninja 1.13.2, SDL2 2.32.10
- Built and run on Windows 11 only; the simulator has not been tried on other platforms
