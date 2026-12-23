/* The board (ESP32-P4 with a 6.2 inch 1280x452 touch screen): what the program gets from it. Nothing here needs an
 * ESP-IDF header, so the code above platform/ can include it. */
#ifndef BOARD_H
#define BOARD_H

#include "hal.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Brings up the screen, the touch and LVGL, then runs the program on the UI task: `start` once, then `step` after every
 * turn of LVGL's timers. Does not return. Only `step` and `start`, and what they call, may use LVGL. */
void board_run(void (*start)(void), void (*step)(uint32_t now_ms));

const hal_clock_t     *board_clock(void);
const hal_lock_t      *board_lock_new(void);   /* nullptr when out of memory */
const hal_runner_t    *board_runner(void);     /* one task per spawn */
const hal_random_t    *board_random(void);
const hal_log_sink_t  *board_log_sink(void);
const hal_http_t      *board_http_offline(void);   /* every request fails: there is no network yet */
const hal_backlight_t *board_backlight(void);
const hal_slide_t     *board_slide(void);

/* Sets the wall clock. The chip keeps it across a reset, but not across a power cut. */
void board_clock_set(int64_t unix_s);

#ifdef __cplusplus
}
#endif
#endif
