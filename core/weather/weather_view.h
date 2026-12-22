/* What the Weather page shows, worked out from the record: the 24 hours of the chart and their sentence, the day tiles, the
 * sun block and how the values read (docs/v2-guide.md). Pure C, no LVGL, no platform headers. */
#ifndef WEATHER_VIEW_H
#define WEATHER_VIEW_H

#include <stddef.h>

#include "base/rec.h"
#include "weather/weather.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum : uint8_t {
    WEATHER_VIEW_LOADING,    /* nothing yet: grey shapes */
    WEATHER_VIEW_READY,
    WEATHER_VIEW_OLD,        /* dimmed, with its age */
    WEATHER_VIEW_NO_WIFI,    /* nothing yet, and nothing will come */
    WEATHER_VIEW_NO_ANSWER   /* nothing yet after WEATHER_WAIT_MS: say so instead of loading for ever */
} weather_state_t;

constexpr uint32_t WEATHER_WAIT_MS = 20'000;

/* `received`: there is a record. `waited_ms`: how long the page has been on screen. */
weather_state_t weather_view_state(bool received, rec_freshness_t freshness, bool wifi_lost, uint32_t waited_ms);

constexpr int WEATHER_CHART_HOURS = 24;
constexpr int WEATHER_VIEW_DAYS = WEATHER_DAYS + 1;   /* today and the next ones */
constexpr int WEATHER_RAIN_LIKELY = 50;               /* percent: from here on the sentence says "likely" */
constexpr int WEATHER_RAIN_POSSIBLE = 20;             /* from here on a chance is written as a number */
constexpr int WEATHER_RAIN_BAR = 5;                   /* a smaller chance has no bar; nor has any hour when none reaches WEATHER_RAIN_POSSIBLE */

/* The hours of the chart, one after the other. No padding holds data, so two charts filled by weather_chart() can be
 * compared with memcmp(). */
typedef struct {
    float   temp[WEATHER_CHART_HOURS];     /* degrees C; NAN when missing */
    int16_t minute[WEATHER_CHART_HOURS];   /* after midnight; -1 when missing */
    uint8_t rain[WEATHER_CHART_HOURS];     /* chance of rain, percent; 0 without a bar */
    uint8_t glyph[WEATHER_CHART_HOURS];    /* weather_glyph_t */
    uint8_t night[WEATHER_CHART_HOURS];    /* 1: the sun is down */
    int16_t first;                         /* where they start in weather_rec_t.hours */
    int8_t  count;                         /* 24, less when the record does not reach that far */
    int8_t  peak;                          /* the hour with the highest chance, to write it there; -1 for none */
    int8_t  from_now;                      /* 1: the first hour is the current one */
} weather_chart_t;

/* `day` 0 is the next 24 hours, 1 to 4 one whole day from midnight. `now_minute` (local; may be missing) skips the hours
 * that went by since the record was made. */
void weather_chart(const weather_rec_t *w, int day, opt_i16_t now_minute, weather_chart_t *out);

/* The sentence over the chart: "Snow likely 14:00 to 22:00", "until", "from", "all day", "Rain possible", "No rain
 * expected". The first likely stretch counts. Empty when no chance is known. */
void weather_rain_line(char *buf, size_t cap, const weather_rec_t *w, const weather_chart_t *chart, bool use24);

/* The tile of a day, 0 (today) to 4. Today's picture and chance are those of the hours that are left. `rain` is missing
 * under WEATHER_RAIN_POSSIBLE. `weekday` of today is missing: its name is "Today". */
weather_day_t weather_day_tile(const weather_rec_t *w, int day, opt_i16_t now_minute);

typedef enum : uint8_t {
    WEATHER_SUN_UNKNOWN,
    WEATHER_SUN_RISES_TODAY,
    WEATHER_SUN_SETS,            /* it is up */
    WEATHER_SUN_RISES_TOMORROW
} weather_sun_state_t;

typedef struct {
    weather_sun_state_t state;
    opt_i16_t           minute;    /* when it rises or sets next */
    opt_i16_t           rose;      /* while it is up: when it rose */
    float               share;     /* and how much of its way it has gone, 0 to 1 */
} weather_sun_t;

weather_sun_t weather_sun(const weather_rec_t *w, opt_i16_t now_minute);

/* "-18" with a degree sign, "--" when missing. */
void weather_degrees_text(char *buf, size_t cap, opt_i16_t tenths_c, bool fahrenheit);

/* A time in a sentence or under a chart: "09:00"; with the 12-hour clock "9 AM", "9:30 AM". */
void weather_time_text(char *buf, size_t cap, int minute, bool use24);

#ifdef __cplusplus
}
#endif
#endif
