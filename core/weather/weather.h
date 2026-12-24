/* Weather data as the pages show it: the record kept in the store, the mapping from a WMO weather
 * code to a glyph and a condition word, the UV bands, and unit conversion for
 * display. Pure C, no LVGL, no platform headers.
 *
 * Temperatures are stored in tenths of a degree Celsius and wind in km/h whatever the unit setting
 * is, so a change of unit only changes how the numbers are drawn and never needs a new fetch. */
#ifndef WEATHER_H
#define WEATHER_H

#include <stdint.h>

#include "settings.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A value that may be missing. A missing value must never be shown as 0. */
typedef struct {
    bool    valid;
    int16_t v;
} opt_i16_t;

constexpr int WEATHER_HOURS = 120;   /* from the current hour: the rest of today, four whole days and a little more */
constexpr int WEATHER_DAYS = 4;
constexpr int WEATHER_CITY_MAX = 48;

typedef struct {
    opt_i16_t minute;   /* minutes after local midnight of the hour's start */
    opt_i16_t code;     /* WMO weather code */
    opt_i16_t is_day;   /* 1 day, 0 night */
    opt_i16_t temp;     /* tenths of a degree C */
    opt_i16_t rain;     /* chance of rain, percent */
} weather_hour_t;

typedef struct {
    opt_i16_t weekday;  /* 0 Sunday .. 6 Saturday */
    opt_i16_t code;
    opt_i16_t high;     /* tenths of a degree C */
    opt_i16_t low;
    opt_i16_t rain;     /* highest chance of rain that day, percent */
} weather_day_t;

/* STORE_WEATHER */
typedef struct {
    char           city[WEATHER_CITY_MAX];
    char           zone[TZ_NAME_MAX];  /* the place's time zone (IANA) as the service names it, "" when it did not */
    opt_i16_t      temp, feels;        /* tenths of a degree C */
    opt_i16_t      code, is_day;
    opt_i16_t      high, low;          /* today, tenths of a degree C */
    opt_i16_t      rain;               /* chance of rain this hour, percent */
    opt_i16_t      wind;               /* km/h */
    opt_i16_t      wind_from;          /* degrees, 0 = from the north */
    opt_i16_t      uv;                 /* UV index this hour, rounded */
    opt_i16_t      aqi;                /* US air quality index now, 0..500; comes from a second request */
    opt_i16_t      sunrise, sunset;    /* minutes after local midnight, today */
    opt_i16_t      next_sunrise;       /* the next sunrise from now: today's before dawn, else tomorrow's */
    opt_i16_t      moonrise, moonset;  /* today; missing on days when the moon does not rise or set */
    weather_hour_t hours[WEATHER_HOURS];
    weather_day_t  days[WEATHER_DAYS];   /* tomorrow onward */
} weather_rec_t;

typedef enum : uint8_t {
    WEATHER_GLYPH_NONE = 0,   /* unknown code: the page shows a dash, never a wrong glyph */
    WEATHER_GLYPH_CLEAR_DAY,
    WEATHER_GLYPH_CLEAR_NIGHT,
    WEATHER_GLYPH_PARTLY_DAY,
    WEATHER_GLYPH_PARTLY_NIGHT,
    WEATHER_GLYPH_OVERCAST,
    WEATHER_GLYPH_FOG,
    WEATHER_GLYPH_DRIZZLE,
    WEATHER_GLYPH_RAIN,
    WEATHER_GLYPH_STORM,
    WEATHER_GLYPH_SNOW,
    WEATHER_GLYPH_SLEET,
    WEATHER_GLYPH_COUNT
} weather_glyph_t;

/* The model's current code can say dry while rain is falling. When the last 15 minutes had at least
 * 0.1 mm (`precip_tenths` >= 1) and the code is a dry one, give the matching precipitation code
 * instead: snow at or below 0 C, drizzle under 0.3 mm, else light rain. Any other input is returned
 * unchanged, including an unknown code. */
opt_i16_t weather_code_with_precip(opt_i16_t code, opt_i16_t precip_tenths, opt_i16_t temp_tenths_c);

/* An unknown `is_day` is treated as day. */
weather_glyph_t weather_glyph(opt_i16_t code, opt_i16_t is_day);

/* The condition word, "Freezing drizzle" at the longest; "--" for an unknown code. */
const char *weather_condition(opt_i16_t code, opt_i16_t is_day);

/* Compass point for a wind direction, 16 points ("N", "NNE", ...). */
const char *weather_compass(int16_t degrees);

typedef enum { WEATHER_UV_LOW, WEATHER_UV_MODERATE, WEATHER_UV_HIGH } weather_uv_band_t;

/* Green 0..5, amber 6..7, coral 8 and up. */
weather_uv_band_t weather_uv_band(int uv);

typedef enum { WEATHER_AQI_GOOD, WEATHER_AQI_MODERATE, WEATHER_AQI_POOR } weather_aqi_band_t;

/* US AQI bands: green 0..50, amber 51..100, coral 101 and up (unhealthy for sensitive groups and worse). */
weather_aqi_band_t weather_aqi_band(int aqi);

/* True for a code under which something falls: drizzle, rain, sleet, snow or a storm. */
[[nodiscard]] bool weather_is_wet(opt_i16_t code);

/* Whether the sun is down at `now_minute` (minutes after midnight): by today's sunrise and sunset when they are known, so
 * it also holds for a record that is some hours old, else by the record's own `is_day`. Unknown is day. */
[[nodiscard]] bool weather_is_dark(const weather_rec_t *w, opt_i16_t now_minute);

/* The hours of one day, `day` days after the day of hours[0] (0 = today, from the current hour on):
 * hours[*first] .. hours[*first + *count - 1]. A day starts where the local time goes back past midnight. False when
 * the record holds no hour of that day. */
[[nodiscard]] bool weather_day_hours(const weather_rec_t *w, int day, int *first, int *count);

/* When the rain or snow now falling stops: the start of the first dry hour (minutes after local midnight), looking
 * less than a day ahead. Rain turning into snow has not stopped. Missing when nothing falls now, when it goes on
 * longer, when an hour on the way is unknown, or when `now_minute` (local; may be missing) is already past the stop. */
opt_i16_t weather_precip_stops(const weather_rec_t *w, opt_i16_t now_minute);

/* Unit choice from the settings. Auto follows the country of the location, which is Canada (Celsius,
 * km/h) until the location provider exists. */
[[nodiscard]] bool weather_use_fahrenheit(const settings_t *s);
[[nodiscard]] bool weather_use_mph(const settings_t *s);

/* Whole degrees in the unit shown, rounded half away from zero. */
int weather_degrees(int16_t tenths_c, bool fahrenheit);
int weather_speed(int16_t kmh, bool mph);

#ifdef __cplusplus
}
#endif
#endif
