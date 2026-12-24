/* The live data of the dashboard, wired the same way in the simulator and on the board: the jobs of the net manager for
 * weather, stocks, flights and the location lookup; which of them run for the page on screen; and what a setting or a
 * found place changes. The host owns the scheduler, the HTTP client and the store, and calls feeds_poll() from the
 * "ui" task. */
#ifndef FEEDS_H
#define FEEDS_H

#include <stdint.h>

#include "base/scheduler.h"
#include "base/store.h"
#include "flights/flights_fetch.h"
#include "hal.h"
#include "pages.h"
#include "place/ipgeo.h"
#include "settings.h"
#include "stocks/stocks_fetch.h"
#include "weather/weather_fetch.h"

#ifdef __cplusplus
extern "C" {
#endif

constexpr uint32_t FEEDS_SETTLE_MS = 400;   /* a page must stay this long before its fetch jobs start: a swipe starts none */

typedef struct {
    sched_t           *net;           /* the net manager */
    settings_t        *settings;
    store_t           *store;
    const hal_clock_t *clock;
    const hal_http_t  *http;
    const hal_lock_t *(*lock_new)(void);   /* the UI and the workers share the fetchers */
} feeds_cfg_t;

typedef struct {
    feeds_cfg_t cfg;
    weather_fetch_t weather;
    stocks_fetch_t  stocks;
    flights_fetch_t flights;
    ipgeo_t         ipgeo;
    int weather_job, stocks_job, flights_job, details_job, geo_job;

    bool own_place;   /* the host chose the weather place itself (the simulator's presets): flights follow it at once */

    const hal_lock_t *lock;        /* guards pending and found: the lookup runs on a worker, the settings belong to the UI */
    bool              pending;
    ipgeo_result_t    found;

    bool     location_changed;
    bool     zone_due;             /* the place is new and its time zone has not arrived */
    uint16_t weather_version;      /* of the weather record the zone was last taken from */
    uint32_t refresh_runs[PAGES_FEED_COUNT];   /* feeds_refresh_page(): the run of the job that answers it */

    int      page;                 /* -1 before the first poll */
    bool     want_weather, want_stocks, want_flights, settled;
    uint32_t page_since;
} feeds_t;

/* Sets up the fetchers from the settings and adds their jobs to `cfg->net`. The weather job stays off until there is a
 * place (feeds_location). False when the scheduler is full. `f` and all of `cfg` must outlive the workers. */
[[nodiscard]] bool feeds_init(feeds_t *f, const feeds_cfg_t *cfg);

/* Location is Auto or Manual, or the saved place changed: the lookup and the weather follow. False when there is no
 * place to use and none will be looked up; the weather job is then left as it was. */
bool feeds_location(feeds_t *f);

/* Call on every turn of the "ui" task's loop: applies a place that was found, keeps its time zone, points the radar at
 * it, and pauses the jobs nobody looks at. With the screen dark or showing the bedside clock only the weather goes on
 * (it is what a waking screen shows first); stocks and planes rest and are fetched at once on waking. */
void feeds_poll(feeds_t *f);

/* The network is back, or the measuring build asks: every job runs now. */
void feeds_refresh(feeds_t *f);
void feeds_reconnected(feeds_t *f);

/* The refresh icon of Weather or Stocks: fetches that page's data now (weather: with the air quality; stocks: the whole
 * list and the shown stock's chart). False when nothing is asked: there is no place yet, or the job is backing off after
 * failures. The pace of the requests and the back-off stay the scheduler's. */
bool feeds_refresh_page(feeds_t *f, pages_feed_t feed);

/* While the answer to it, or a failure, is still to come. */
bool feeds_page_refreshing(feeds_t *f, pages_feed_t feed);

/* The stock the Stocks page shows. */
void feeds_stock_selected(feeds_t *f, const char *symbol);

#ifdef __cplusplus
}
#endif
#endif
