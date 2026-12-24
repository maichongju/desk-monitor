# Hardware

From the board schematic and the screen manual, and checked on the board on 2026-12-22 where marked **(tested)**. The board's own answer wins where they differ.

## Board: "Esp32p4-Aibox", schematic V1.0

- SoC: ESP32-P4NRW32, rev v3.2, with 32 MB PSRAM at 200 MHz **(tested)**.
- Flash: 16 MB **(tested)**. The schematic's "FLASH 32M" is wrong for this board.
- Wi-Fi: ESP32-C5-MINI-1-N4 with 4 MB flash of its own, on SDIO slot 1, one data line at 40 MHz **(tested)**. Ours arrived without any software: it needs ESP-Hosted before there is Wi-Fi.
- Memory card: microSD on SDIO slot 0, four data lines, FAT32 **(tested with 32 GB)**. The card-detect pin is not connected.
- Motion sensor: SC7A20 at 0x19 on I2C0 **(tested)**, not the QMI8658A of the schematic. Not used by the dashboard.
- Power chip AXP2101; audio ES8389 with two NS4150B amplifiers and two microphones; a connector for an OV2710 camera. None is used by the dashboard.
- Two USB-C ports: "Serial" (flashing and the log) and "USB" (high speed).
- Keys: PWRON, and BOOT on GPIO35.
- Backlight: SY7200 driver, dimmed over GPIO30 **(tested)**.
- Screen connector: 30-pin FPC "LCD-MIPI-4IN".

## Screen: HL062CTIPS-M (manual REV 01, 2026-05-24, "Preliminary")

- 6.2" IPS, 452 x 1280 upright, used turned to 1280 x 452, 60 Hz **(tested)**. Driver AXS15260D, MIPI-DSI, 16.7 million colours.
- Module 60 x 160.6 x 3.875 mm, active area 52.423 x 148.454 mm, 360 cd/m2 typical, contrast 1000:1, viewing angle 85 degrees on all sides.
- Touch: I2C address 0x3B, interrupt on GPIO27 **(tested)**, on a 6-pin FPC of its own.
- VDD and IOVCC 3.1 to 3.5 V (3.3 typical), 4.0 V absolute maximum. Backlight 12 LEDs, 9.0 V at 80 mA.
- The touch reset is joined to the screen's reset on the FPC, so the host must not drive it.
- Screen reset: low for at least 10 us, then 5 ms before the first command, and 120 ms after Sleep Out. Touch reset: low for at least 5 ms, first points after 200 ms.
- Storage 0 to 35 C. The warranty ends if the circuit is changed or the glass is broken.
