# Hardware facts (from the board schematic and HL062 manual PDFs, read 2026-11-01)

Tested on the board 2026-12-22: screen (60 Hz), touch at 0x3B, backlight dimming, 16 MB flash, 32 MB PSRAM. The motion sensor on the board is an SC7A20, not the QMI8658A of the schematic.

## Board: "Esp32p4-Aibox" schematic V1.0 (file dated 2026-07-14; product page says rev R5)
- SoC module: MK-MCU-ESP32-P4NRW32; C5: ESP32-C5-MINI-1-N4 (SDIO slave), C5 UART header U14
- Flash: schematic page shows "FLASH 32M" (unclear if 32 Mbit or 32 MB) -> vendor sdkconfig says 16MB. CHECK boot log.
- IMU: QMI8658A on I2C0 (NOT SC7A20 as vendor firmware assumes)
- PMIC AXP2101; audio ES8389 + 2x NS4150B amps, 2 mics; OV2710 CSI camera port; BLTM3 block
- Two USB-C: "Serial" (USB-Serial-JTAG, flashing) and "USB" (HS USB DP/DM)
- Keys: PWRON, IO35/BOOT. microSD 4-line, 51k pull-ups, CD not connected
- Backlight: SY7200 boost LED driver, enable/PWM pin BL_CTR <- P4 net LCD_BL; PA_CTRL for amp
- LCD connector on board: 30-pin FPC "LCD-MIPI-4IN" (LEDA/LEDK, 3.3V, LCD_RST, DSI lanes, TP_INT/SDA/SCL/RST)

## Screen: HL062CTIPS-M (spec REV 01, 2026-05-24, "Preliminary")
- 6.2" IPS, 452(RGB) x 1280, driver AXS15260D (RAMless), MIPI-DSI 2/3/4 lane, 60 Hz, 16.7M colours
- Module 60 x 160.6 x 3.875 mm, active area 52.423 x 148.454 mm, 360 cd/m2 typ
- VDD and IOVCC 3.1-3.5 V (3.3 typ), abs max 4.0 V
- LCD FPC is 40-pin; touch is a SEPARATE 6-pin FPC (TP_SCL, TP_SDA, TP_INT, GND, TP_VDD, TP_RST)
- TP_RST is shorted to LCD RST on the FPC: host must leave it high-impedance / NC
- Backlight: 12 LEDs (3 series x 4 parallel), Vf 9.0 V @ 80 mA (needs boost driver, board has SY7200)
- Pages 11-19 read. No power-up/down sequence is given: manual only says "follow the driver IC specification" (AXS15260D datasheet not in hand)
- LCD reset (RESX): low pulse >= 10 us (<5 us ignored); wait 5 ms after release before sending commands; Sleep Out needs 120 ms before the next command
- Touch reset: low >= 5 ms; touch reports points >= 200 ms after reset; TP INT goes low when data is ready
- Optical: viewing angle 85 deg all sides, 1000:1 contrast, 360 cd/m2 typ, response 30 ms, NTSC 60%
- Storage 0-35 C, anti-ESD handling, FPC solder < 300 C / 3 s; warranty void if circuit modified or glass broken

## Open questions
1. Screen cable/adapter: vendor says they supply all hardware (told by user 2026-11-01); no action unless the screen does not light up
2. Flash size (4 MB vs 16 MB?) and PSRAM (32 MB per module name P4NRW32) - confirm from boot log
3. Which board revision does the vendor firmware target (sc7a20 vs QMI8658A)? SC7A20 init will fail here (non-fatal).
4. Touch controller I2C address (vendor says 0x3B) - confirm on hardware
