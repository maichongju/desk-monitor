/* The board (ESP32-P4 with a 6.2 inch 1280x452 touch screen): what the program gets from it. Nothing here needs an
 * ESP-IDF header, so the code above platform/ can include it. */
#ifndef BOARD_H
#define BOARD_H

#include "hal.h"
#include "logsave.h"

#ifdef __cplusplus
extern "C" {
#endif

#define BOARD_HOST_NAME "dashboard"   /* dashboard.local */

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
const hal_tls_t       *board_tls(void);            /* one connection at a time: the printer link's */
const hal_http_t      *board_http_offline(void);   /* every request fails: for what must not ask the network */
const hal_backlight_t *board_backlight(void);
/* The radio (the ESP32-C5 behind ESP-Hosted). The first call starts bringing it up, on a task of its own. */
const hal_wifi_t      *board_wifi(void);
void                   board_wifi_off(bool off);   /* the station off and on again, for tests */
const hal_slide_t     *board_slide(void);

/* The web server (web_server.c): the watchlist page, the printer setup page, their API and the PC agent's WebSocket.
 * The pages are gzipped bytes that stay. `api` answers one API request (core/web_service.h) and is called from
 * board_web_poll(), so on the UI task. */
typedef struct {
    const unsigned char *watch_page, *printer_page;
    size_t               watch_page_len, printer_page_len;
    int (*api)(void *ctx, const char *method, const char *path, const char *body, size_t body_len, char *out, size_t cap);
    void *ctx;
} board_web_cfg_t;

/* Call once, after board_wifi(). False when it could not start; the other two then do nothing. */
bool board_web_start(const board_web_cfg_t *cfg);
void board_web_poll(void);                 /* UI task, every turn */
const hal_pclink_t *board_web_pclink(void);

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

/* The log saved to the memory card (logtask.c). Call once, early: lines from before a reset are taken over, ESP-IDF's
 * warnings and errors are gathered from here on, and a low priority task writes. The caller adds its sink to the logger
 * and sets the options and the time. nullptr when there is no memory for it. */
logsave_t  *board_log_start(void);
const char *board_reset_reason(void);   /* why the chip started, in words */

/* Three words in memory that survives a reset. After a power cut they are zero. */
uint32_t *board_kept_words(void);

#ifdef __cplusplus
}
#endif
#endif
