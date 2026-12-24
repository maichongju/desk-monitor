/* The Focus timer: one countdown with a chosen length, started, paused and stopped from the pull-down menu and shown on
 * Home. Pure C, no LVGL, no platform headers. The state lives only in memory. When the countdown ends the timer goes
 * back to ready at the chosen length. */
#ifndef FOCUS_H
#define FOCUS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

constexpr int FOCUS_PRESET_COUNT = 4;   /* the buttons of the menu: 15, 25, 45 and 60 minutes */
constexpr int FOCUS_MIN_MINUTES = 5;
constexpr int FOCUS_MAX_MINUTES = 120;

typedef enum : uint8_t { FOCUS_IDLE, FOCUS_RUNNING, FOCUS_PAUSED } focus_state_t;

typedef struct {
    focus_state_t state;
    int32_t       minutes;        /* the chosen length */
    uint32_t      remaining_ms;   /* valid while running or paused */
    uint32_t      last_ms;        /* the time of the last tick, while running */
    int16_t       end_minute;     /* when it ends, minutes after midnight: focus_track_end(); -1 = unknown or not running */
    bool          done;           /* a countdown ended and nobody has tapped since: "Time is up" */
} focus_t;

/* The length of quick-set button `index` in minutes; 0 for an index out of range. */
int focus_preset(int index);

/* Ready at `minutes` (clamped to the allowed range). */
void focus_init(focus_t *f, int minutes);

/* Changes the chosen length. Ignored unless the timer is ready (neither running nor paused). */
void focus_set_minutes(focus_t *f, int minutes);

/* A tap on the timer: ready starts it, running pauses it, paused resumes it. */
void focus_toggle(focus_t *f, uint32_t now_ms);

/* Stops a running or paused countdown: ready again at the chosen length, without "Time is up". */
void focus_stop(focus_t *f);

/* Clears `done` (a tap on the "Time is up" block). A new countdown clears it too. */
void focus_dismiss(focus_t *f);

/* Advances a running timer to `now_ms`. True when it has just reached zero (it is then ready again). */
bool focus_tick(focus_t *f, uint32_t now_ms);

/* Keeps `end_minute` for a running timer, from the time of day now (negative = unknown). The clock has no seconds, so
 * the first answer is kept while it is right to a minute; the shown time does not jump back and forth. */
void focus_track_end(focus_t *f, int now_minute);

/* Minutes left as Home shows them, rounded up. */
[[nodiscard]] int focus_minutes_left(const focus_t *f);

[[nodiscard]] bool focus_running(const focus_t *f);

/* Seconds the timer shows: the chosen length while ready, the time left otherwise (rounded up). */
[[nodiscard]] int focus_seconds(const focus_t *f);

/* "25:00", "18:42", "60:00". */
void focus_fmt(char *buf, size_t cap, int seconds);

#ifdef __cplusplus
}
#endif
#endif
