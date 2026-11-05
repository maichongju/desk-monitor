/* The weather job: fetch the Open-Meteo forecast for the place, parse it and publish it as
 * STORE_WEATHER. The scheduler calls weather_fetch_run() and owns the timing and the back-off after a
 * failure; a failed run keeps the last good record, which then ages into stale and offline in the
 * store. Pure C; the network comes in through hal_http_t, so tests use a fake. */
#ifndef WEATHER_FETCH_H
#define WEATHER_FETCH_H

#include <stddef.h>
#include <stdint.h>

#include "hal.h"
#include "weather/openmeteo.h"
#include "base/store.h"

#ifdef __cplusplus
extern "C" {
#endif

constexpr uint32_t WEATHER_FETCH_PERIOD_MS = 20 * 60'000;   /* design.md: every 15 to 30 minutes */
constexpr uint32_t WEATHER_MAX_AGE_MS = 30 * 60'000;        /* bind STORE_WEATHER with this */
constexpr uint32_t WEATHER_HTTP_TIMEOUT_MS = 10'000;
constexpr uint32_t WEATHER_AQI_KEEP_MS = 3 * 60 * 60'000;   /* an air reading that failed to refresh shows for this long */

typedef struct {
    const hal_http_t  *http;
    const hal_clock_t *clock;
    store_t           *store;
    place_t            place;
    char               reply[OPENMETEO_REPLY_MAX];
    size_t             len;
    bool               overflow;
    opt_i16_t          aqi;       /* last air quality read, reused when a later air request fails */
    uint32_t           aqi_ms;    /* when it was read */
    place_t            aqi_place; /* where it was read: another place never inherits it */
} weather_fetch_t;

/* Everything passed in must outlive `f`. */
void weather_fetch_init(weather_fetch_t *f, const hal_http_t *http, const hal_clock_t *clock, store_t *store,
                        const place_t *place);

/* Changes the place; the caller then triggers the job so the page does not wait for the next period. */
void weather_fetch_set_place(weather_fetch_t *f, const place_t *place);

/* One run, for sched_spec_t.run with `user` = the weather_fetch_t. True when a record was published. */
bool weather_fetch_run(void *user);

#ifdef __cplusplus
}
#endif
#endif
