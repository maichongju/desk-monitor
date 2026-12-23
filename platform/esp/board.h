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

/* Restarts the program, running what board_on_restart() was given. */
void board_restart(void);
/* The settings store's entries, used and in all (32 bytes each). */
void board_kv_usage(unsigned *used, unsigned *total);

/* `fn` runs before a restart made by the program (not after a crash). */
void board_on_restart(void (*fn)(void));

/* The settings store, on NVS. The first call opens it; when that fails every value reads as not stored. */
hal_kv_t              *board_kv(void);
const hal_clock_t     *board_clock(void);
const hal_lock_t      *board_lock_new(void);   /* nullptr when out of memory */
const hal_runner_t    *board_runner(void);     /* one task per spawn, its stack in PSRAM */
const hal_random_t    *board_random(void);
const hal_log_sink_t  *board_log_sink(void);
const hal_http_t      *board_http(void);           /* HTTPS through the radio; call it once before starting workers */
const hal_http_t      *board_http_offline(void);   /* every request fails: for what must not ask the network */
const hal_backlight_t *board_backlight(void);
/* The radio (the ESP32-C5 behind ESP-Hosted). The first call starts bringing it up, on a task of its own. */
const hal_wifi_t      *board_wifi(void);
void                   board_wifi_off(bool off);   /* the station off and on again, for tests */
const hal_slide_t     *board_slide(void);

/* The chip's clock: milliseconds since 1970. It keeps running through a reset, not through a power cut, and holds
 * whatever it was last set to (or counts from 0); core/time_mark.h says whether that is a real time. With `utc` the
 * value is UTC and board_clock()->unix_s() answers with it; without, unix_s() stays 0. */
void    board_clock_set_ms(int64_t ms, bool utc);
int64_t board_clock_ms(void);
void    board_clock_trust_utc(void);   /* what the chip's clock holds is UTC */

/* Network time (SNTP): at start and once a day, whenever the network is up. It does not write the chip's clock, which
 * may hold a time set by hand; board_clock()->unix_s() answers with it all the same. */
void board_sntp_start(void);                    /* call once, after board_wifi() */
bool board_sntp_take(void);                     /* true once after each answer */
bool board_net_unix_ms(int64_t *unix_ms);       /* false before the first answer */

/* Three words in memory that survives a reset. After a power cut they are zero. */
uint32_t *board_kept_words(void);

#ifdef __cplusplus
}
#endif
#endif
