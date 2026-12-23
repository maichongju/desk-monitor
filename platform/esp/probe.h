/* For measuring and for checking the board without looking at it (firmware/main/bench.c): made-up touches, frame counts,
 * the pictures themselves and the memory in use. Nothing here needs an ESP-IDF header. */
#ifndef BOARD_PROBE_H
#define BOARD_PROBE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Frames LVGL has shown, and the time it spent copying and waiting, in microseconds. */
typedef struct {
    uint32_t frames;
    uint64_t copy_us, wait_us;
} display_stats_t;
display_stats_t display_stats(void);

typedef struct {
    uint32_t frames;        /* slide pictures shown */
    uint64_t draw_us;       /* copying them */
    int64_t  first_shown;   /* when the first one of this slide was on screen, board_us() time */
} slide_stats_t;
slide_stats_t slide_stats(void);

/* A made-up touch: goes the way of a real one. */
void touch_inject(int x, int y, bool pressed);

int64_t board_us(void);
/* What the backlight was last set to, 0 to 100. */
int board_light(void);
/* The time the UI task has spent inside LVGL's timers, in microseconds. */
uint64_t board_ui_busy_us(void);
/* The time it has spent in the program's own turns (page refreshes), and the longest one since this was last asked. */
uint64_t board_ui_step_us(void);
uint64_t board_ui_step_worst_us(void);

/* Runs `script` on a task of its own, with the serial port ready for probe_line(). */
void probe_start(void (*script)(void));
/* A line typed on the serial port, without its end. Waits for one. */
void probe_line(char *out, size_t size);
void probe_sleep_ms(uint32_t ms);
/* Runs `fn` on the UI task between two of its turns and waits until it has. */
void probe_on_ui(void (*fn)(void *arg), void *arg);
/* Writes a picture to the serial port, packed. `shown` false: the screen as LVGL drew it, 1280x452. `shown` true: the
 * frame buffer on the panel, 452x1280. */
void probe_dump(bool shown);
/* Free memory and every task's unused stack. */
void probe_memory(void);

#ifdef __cplusplus
}
#endif
#endif
