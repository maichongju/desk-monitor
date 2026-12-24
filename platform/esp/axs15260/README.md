# AXS15260D panel driver

`esp_lcd_axs15260.c` and `.h` are the panel driver of the board's maker (repository `Ergou-/esp32-p4xc5-aibox` on Gitee,
component `esp_lcd_axs15260`), copied unchanged. Each file is marked `SPDX-License-Identifier: Apache-2.0`; the licence
text is in `LICENSE`. It holds the panel's start-up register sequence and its timing. The dashboard changes the pixel
clock and the number of frame buffers from outside (`../panel.c`).
