/* Open-Meteo forecast: the request URL for a place and the parser that turns the reply into a
 * weather record. No network here; the HAL fetches and weather_fetch ties the two together.
 * Pure C, no LVGL, no platform headers. */
#ifndef OPENMETEO_H
#define OPENMETEO_H

#include <stddef.h>

#include "place/place.h"
#include "weather/weather.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Longest reply the parser is asked to handle. With 120 hours a reply for one place is about 6 KB, and about 7 KB
 * with the widest value in every field; the rest is room to spare. */
constexpr size_t OPENMETEO_REPLY_MAX = 16 * 1024;

/* Buffer size that always holds the request URL. */
constexpr size_t OPENMETEO_URL_MAX = 640;

/* Writes the forecast URL for `place` into `buf` (current conditions, the next WEATHER_HOURS hours, five days).
 * Returns the length, or 0 if it does not fit in `cap` bytes. Times come back in the place's own
 * time zone, and temperatures in Celsius and wind in km/h whatever the unit setting is. */
size_t openmeteo_url(char *buf, size_t cap, const place_t *place);

typedef enum {
    OPENMETEO_OK = 0,
    OPENMETEO_BAD_JSON,    /* not JSON, or cut off */
    OPENMETEO_API_ERROR,   /* the service answered with {"error":true,...} */
    OPENMETEO_NO_DATA      /* valid JSON without a "current" section */
} openmeteo_status_t;

/* Fills `out` from a reply. Anything the reply lacks stays invalid (never 0), so one missing field
 * costs only its own value. `out->city` is left empty for the caller to fill. On a failure `out` is
 * zeroed. */
openmeteo_status_t openmeteo_parse(const char *text, size_t len, weather_rec_t *out);

/* Air quality is a separate Open-Meteo service and request. Its reply is small (about 300 bytes). */
constexpr size_t OPENMETEO_AIR_URL_MAX = 256;

/* URL for the current US AQI at `place`. Returns the length, or 0 if it does not fit in `cap` bytes. */
size_t openmeteo_air_url(char *buf, size_t cap, const place_t *place);

/* Reads "current.us_aqi" from an air quality reply into `aqi`, which stays invalid when the value is
 * absent, null or out of range. Same statuses as openmeteo_parse; OPENMETEO_NO_DATA when there is no
 * "current" section. */
openmeteo_status_t openmeteo_parse_air(const char *text, size_t len, opt_i16_t *aqi);

#ifdef __cplusplus
}
#endif
#endif
