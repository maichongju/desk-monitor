/* The manual clock (Settings > Time & place > Clock > Manual): a wall time the user typed in, kept running from a
 * monotonic ms clock. It is not corrected, so it drifts, and it is lost at power-off (the Settings page says so). The
 * board keeps it across a restart in the chip's clock (firmware/main/time_keeper.c). Pure C, no LVGL, no platform
 * headers. */
#ifndef MANUAL_CLOCK_H
#define MANUAL_CLOCK_H

#include <stdbool.h>
#include <stdint.h>

#include "hal.h"

#ifdef __cplusplus
extern "C" {
#endif

constexpr int MANUAL_CLOCK_YEAR_MIN = 2025;
constexpr int MANUAL_CLOCK_YEAR_MAX = 2099;

/* Local wall time, as it reads on the wall (the time zone is already applied). */
typedef struct {
    int year;      /* MANUAL_CLOCK_YEAR_MIN .. MANUAL_CLOCK_YEAR_MAX */
    int month;     /* 1..12 */
    int day;       /* 1..days in the month */
    int hour;      /* 0..23 */
    int minute;    /* 0..59 */
    int second;    /* 0..59 */
    int weekday;   /* 0 Sunday .. 6 Saturday; filled by manual_clock_get(), ignored by manual_clock_set() */
} wall_time_t;

typedef struct {
    const hal_clock_t *clock;   /* the monotonic ms clock every caller shares */
    bool     set;
    uint32_t revision;   /* counts manual_clock_set() */
    int64_t  base_s;    /* local seconds since 1970-01-01 00:00 (the time zone is not applied again) at base_ms */
    uint32_t base_ms;
} manual_clock_t;

/* Not set until the first manual_clock_set(). `clock` is the one monotonic ms clock the time provider and the Settings
 * page both use, so they always agree; it must outlive `c`. */
void manual_clock_init(manual_clock_t *c, const hal_clock_t *clock);

/* 28..31; 0 for a month outside 1..12. */
int manual_clock_days_in_month(int year, int month);

/* True when every field is in range (the day fits its month, leap years included). */
bool manual_clock_valid(const wall_time_t *t);

/* Starts the clock at `t`, now. False (and nothing changes) when `t` is not valid. */
bool manual_clock_set(manual_clock_t *c, const wall_time_t *t);

/* The wall time now. False when the clock was never set. It folds the elapsed time into the base, so call it at
 * least once every 49 days (the ms counter wraps) or the time is lost; the time provider calls it every second. */
bool manual_clock_get(manual_clock_t *c, wall_time_t *out);

/* The wall time now, in milliseconds since 1970-01-01 00:00 local time; 0 when the clock was never set. */
int64_t manual_clock_local_ms(manual_clock_t *c);

/* Continues from a time kept across a restart, as manual_clock_local_ms() gave it. False (and nothing changes) for a
 * time outside the years the clock takes. Does not count as a new setting (`revision`). */
bool manual_clock_restore(manual_clock_t *c, int64_t local_ms);

#ifdef __cplusplus
}
#endif
#endif
