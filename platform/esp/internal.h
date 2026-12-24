/* Between the board's own files. */
#ifndef BOARD_INTERNAL_H
#define BOARD_INTERNAL_H

#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"
#include "probe.h"

#define SCREEN_W 1280   /* as the user sees it */
#define SCREEN_H 452
#define PANEL_W  452    /* the panel is mounted a quarter turn round */
#define PANEL_H  1280
#define FRAME_BYTES ((size_t)SCREEN_W * SCREEN_H * 3)

/* ---- panel.c: the two frame buffers ---- */

/* Call on the task's core that will flip: the panel's interrupt is taken there. */
void panel_start(void);
/* Copies the `w` x `h` block at `sx`, `sy` of `src` (a picture `src_w` wide and `src_h` high, the right way up) into the
 * frame buffer that is not shown, at screen place `dx`, `dy`. */
void panel_copy(const void *src, int src_w, int src_h, int sx, int sy, int w, int h, int dx, int dy);
/* Shows the buffer just written and returns when the other one is free to write. Only one task at a time. */
void panel_flip(void);
/* 0 (off) to 100. */
void panel_light(int percent);
/* The frame buffer on the panel, 452x1280. */
const uint8_t *panel_shown(void);

/* ---- display.c: LVGL on the panel ---- */

lv_display_t *display_start(void);
/* The whole screen as LVGL last drew it, the right way up. */
const uint8_t *display_canvas(void);
/* Gives the buffer that is not shown what the shown one has. */
void display_catch_up(void);

/* ---- touch.c ---- */

void touch_start(lv_display_t *disp);

/* ---- probe.c ---- */

void probe_poll(void);

#endif
