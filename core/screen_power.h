/* What the screen shows: the pages, the bedside clock or nothing (docs/design.md section 6). One decision for "Screen
 * off", "Sleep when not touched", "Turn off every night" and the bedside clock; ui/shell.c only applies it. Pure C, no
 * LVGL, no platform headers. */
#ifndef SCREEN_POWER_H
#define SCREEN_POWER_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

constexpr uint32_t SCREEN_NIGHT_IDLE_MS = 60'000;   /* woken at night, it goes off again after this long */

typedef enum : uint8_t { SCREEN_PAGES, SCREEN_CLOCK, SCREEN_OFF } screen_show_t;

/* Why the screen is off. */
typedef enum : uint8_t {
    SCREEN_OFF_BY_HAND,    /* "Screen off": only a touch brings it back */
    SCREEN_OFF_BY_IDLE,    /* "Sleep when not touched": a touch, or the bedside clock's hours */
    SCREEN_OFF_BY_NIGHT    /* "Turn off every night": a touch, or the end of the hours */
} screen_off_by_t;

typedef struct {
    uint32_t idle_ms;          /* since the last touch */
    int      minute;           /* of the day; -1 while the time is not known */
    int32_t  sleep_s;          /* "Sleep when not touched", 0 = never */
    bool     night_on;         /* "Turn off every night" and its hours */
    int      night_from, night_to;
    bool     clock_on;         /* the bedside clock and its hours */
    int      clock_from, clock_to;
    bool     focus;            /* a Focus timer runs, is paused or is up: the screen stays on */
    bool     code;             /* a code with a countdown is shown: the screen stays on */
    bool     busy;             /* Settings or an edit screen: the bedside clock does not cover it */
} screen_power_in_t;

typedef struct {
    screen_show_t   show;
    screen_off_by_t by;            /* valid while show is SCREEN_OFF */
    uint32_t        since_ms;      /* the untouched time does not count from before this */
    bool            held;          /* focus or code, at the last run */
    bool            clock_hours;   /* at the last run */
    bool            clock_by_hand; /* SCREEN_CLOCK was started by hand: only a touch ends it (the night still wins) */
} screen_power_t;

/* The pages, from now on. */
void screen_power_init(screen_power_t *p, uint32_t now_ms);

/* Set by hand: "Screen off" (SCREEN_OFF), "Bedside" (SCREEN_CLOCK), a screenshot and the measuring build. A clock set
 * this way stays whatever the bedside clock's setting and hours say, until a touch; "Turn off every night" still turns
 * the screen off over it, and when that night ends the screen does what it does after any night. */
void screen_power_set(screen_power_t *p, screen_show_t show, uint32_t now_ms);

/* The touch that sent a cover away. */
void screen_power_touch(screen_power_t *p, uint32_t now_ms);

/* Call a few times a second. Returns what to show now. */
screen_show_t screen_power_run(screen_power_t *p, const screen_power_in_t *in, uint32_t now_ms);

#ifdef __cplusplus
}
#endif
#endif
