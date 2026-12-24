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
#include "base/net_status.h"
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
    const hal_lock_t  *lock;      /* set after init when the UI and a worker both use `f`; nullptr = one task. Guards place. */
    place_t            place;
    unsigned           place_gen; /* counts changes of the place, so a run can tell it was overtaken */
    char               reply[OPENMETEO_REPLY_MAX];
    size_t             len;
    bool               overflow;
    weather_rec_t      rec;       /* the record being built; here and not on the worker's small stack */
    opt_i16_t          aqi;       /* last air quality read, reused when a later air request fails */
    uint32_t           aqi_ms;    /* when it was read */
    place_t            aqi_place; /* where it was read: another place never inherits it */
} weather_fetch_t;

/* Everything passed in must outlive `f`. */
void weather_fetch_init(weather_fetch_t *f, const hal_http_t *http, const hal_clock_t *clock, store_t *store,
                        const place_t *place);

/* Changes the place; the caller then triggers the job so the page does not wait for the next period. */
void weather_fetch_set_place(weather_fetch_t *f, const place_t *place);

/* The place now in use (a copy; safe from the UI while a worker runs). */
void weather_fetch_get_place(weather_fetch_t *f, place_t *out);

/* One run, for sched_spec_t.run_net with `user` = the weather_fetch_t. NET_OK when a record was published; a place
 * changed during the request gives NET_CANCELLED and nothing is published (the scheduler runs it again at once). */
net_result_t weather_fetch_run(void *user);

#ifdef __cplusplus
}
#endif
#endif
