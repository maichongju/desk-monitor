#define LOG_TAG "feeds"

#include <string.h>

#include "base/lockutil.h"
#include "base/logger.h"
#include "cover.h"
#include "feeds.h"
#include "flights/flights.h"
#include "pages.h"
#include "records.h"
#include "shell.h"

static uint32_t now_ms(const feeds_t *f)
{
    return f->cfg.clock->now_ms(f->cfg.clock->ctx);
}

/* Runs on the worker that did the lookup: only hands the place over. The settings are not thread safe. */
static void on_geo_place(void *user, const ipgeo_result_t *found)
{
    feeds_t *f = user;
    lock_take(f->lock);
    f->found = *found;
    f->pending = true;
    lock_give(f->lock);
}

static void apply_watchlist(feeds_t *f)
{
    const char *symbols[STOCKS_MAX];
    int n = settings_watch_count(f->cfg.settings);
    for (int i = 0; i < n; i++) {
        symbols[i] = settings_watch_symbol(f->cfg.settings, i);
    }
    stocks_fetch_set_list(&f->stocks, symbols, (size_t)n);
}

static void apply_stocks(feeds_t *f)
{
    stocks_fetch_set_extended(&f->stocks, f->cfg.settings->v.st_ext != 0);
    stocks_fetch_set_refresh(&f->stocks, (uint32_t)f->cfg.settings->v.st_refresh * 60'000u);
}

/* The radius step and the units (the steps are kilometres in Metric). */
static void apply_flights(feeds_t *f)
{
    const settings_t *s = f->cfg.settings;
    if (flights_fetch_set_radius(&f->flights, flights_radius_nm((int)s->v.fl_radius, (int)s->v.fl_units))) {
        (void)sched_trigger(f->cfg.net, f->flights_job, now_ms(f));
    }
}

static void on_setting(const char *key, void *user)
{
    feeds_t *f = user;
    if (!strcmp(key, "st.list")) {
        apply_watchlist(f);
        apply_stocks(f);
    } else if (!strcmp(key, "st.refresh") || !strcmp(key, "st.ext")) {
        apply_stocks(f);
    } else if (!strcmp(key, "fl.radius") || !strcmp(key, "fl.units")) {
        apply_flights(f);
    } else if (!strcmp(key, "loc.auto") || !strcmp(key, "loc.place")) {
        f->location_changed = true;
    }
}

static int add_job(feeds_t *f, const char *name, sched_net_fn_t run, void *user, uint32_t period_ms, sched_prio_t prio)
{
    return sched_add(f->cfg.net, &(sched_spec_t){.name = name, .run_net = run, .user = user, .period_ms = period_ms,
                                                 .priority = prio}, now_ms(f));
}

bool feeds_init(feeds_t *f, const feeds_cfg_t *cfg)
{
    memset(f, 0, sizeof *f);
    f->cfg = *cfg;
    f->page = -1;
    f->lock = cfg->lock_new();
    weather_fetch_init(&f->weather, cfg->http, cfg->clock, cfg->store, &PLACE_DEFAULT);
    f->weather.lock = cfg->lock_new();
    stocks_fetch_init(&f->stocks, cfg->http, cfg->clock, cfg->store);
    f->stocks.lock = cfg->lock_new();
    flights_fetch_init(&f->flights, cfg->http, cfg->clock, cfg->store);
    f->flights.lock = cfg->lock_new();
    ipgeo_init(&f->ipgeo, cfg->http, on_geo_place, f);
    f->weather_job = add_job(f, "weather", weather_fetch_run, &f->weather, WEATHER_FETCH_PERIOD_MS, SCHED_PRIO_NORMAL);
    f->stocks_job = add_job(f, "stocks", stocks_fetch_run, &f->stocks, STOCKS_RUN_PERIOD_MS, SCHED_PRIO_NORMAL);
    /* Two jobs: the radar itself, and the routes and types that only decorate it, which never hold the radar up. */
    f->flights_job = add_job(f, "flights", flights_positions_run, &f->flights, FLIGHTS_POSITION_PERIOD_MS, SCHED_PRIO_HIGH);
    f->details_job = add_job(f, "flight-details", flights_details_run, &f->flights, FLIGHTS_RUN_PERIOD_MS, SCHED_PRIO_LOW);
    f->geo_job = add_job(f, "ipgeo", ipgeo_run, &f->ipgeo, IPGEO_FETCH_PERIOD_MS, SCHED_PRIO_NORMAL);
    if (f->weather_job < 0 || f->stocks_job < 0 || f->flights_job < 0 || f->details_job < 0 || f->geo_job < 0) {
        return false;
    }
    (void)sched_enable(cfg->net, f->weather_job, false, now_ms(f));
    apply_watchlist(f);
    apply_stocks(f);
    apply_flights(f);
    return settings_subscribe(cfg->settings, on_setting, f);
}

bool feeds_location(feeds_t *f)
{
    bool auto_place = f->cfg.settings->v.loc_auto != 0;
    f->location_changed = false;
    if (sched_is_enabled(f->cfg.net, f->geo_job) != auto_place) {
        if (auto_place) {
            f->ipgeo.have_last = false;   /* report the place found even if it is the one found before: a city chosen by
                                             hand has taken its place meanwhile (the job is off, no worker has it) */
        }
        (void)sched_enable(f->cfg.net, f->geo_job, auto_place, now_ms(f));   /* enabling looks again, like a Wi-Fi join */
    }
    place_info_t saved;
    bool have = settings_get_place(f->cfg.settings, &saved);
    if (have) {
        weather_fetch_set_place(&f->weather, &saved.place);
    }
    if (!auto_place && !have) {
        return false;
    }
    (void)sched_enable(f->cfg.net, f->weather_job, have, now_ms(f));
    if (have) {
        f->zone_due = true;
        (void)sched_trigger(f->cfg.net, f->weather_job, now_ms(f));   /* the place may have changed: fetch for it now */
    }
    return true;
}

/* A place the lookup found becomes the saved one. */
static void take_found_place(feeds_t *f)
{
    ipgeo_result_t found;
    lock_take(f->lock);
    bool have = f->pending;
    if (have) {
        found = f->found;
        f->pending = false;
    }
    lock_give(f->lock);
    if (!have) {
        return;
    }
    settings_set_place(f->cfg.settings, &found, now_ms(f));
    weather_fetch_set_place(&f->weather, &found.place);
    (void)sched_enable(f->cfg.net, f->weather_job, true, now_ms(f));
    f->zone_due = true;
    LOG_I("a place was found from the network address");
}

/* The weather reply names the place's time zone; the clock needs it (place/tz.h). */
static void take_zone(feeds_t *f)
{
    store_info_t info;
    if (!store_info(f->cfg.store, STORE_WEATHER, now_ms(f), &info) || info.version == f->weather_version) {
        return;
    }
    static weather_rec_t rec;   /* only the "ui" task comes here */
    if (!store_read(f->cfg.store, STORE_WEATHER, &rec, sizeof rec, now_ms(f), &info)) {
        return;
    }
    f->weather_version = info.version;
    if (rec.zone[0] != '\0') {
        settings_set_zone(f->cfg.settings, rec.zone, now_ms(f));
        f->zone_due = false;
    }
}

/* Fetch only for what is on screen; Home shows weather, stocks and the closest plane. Leaving a page pauses its jobs at
 * once (a request in flight is dropped); arriving resumes them only after the page has stayed for FEEDS_SETTLE_MS, so
 * swiping through pages starts no request nobody looks at. The first page of the run starts at once. */
static void gate(feeds_t *f)
{
    sched_t *net = f->cfg.net;
    int      shown = shell_page();
    bool     dark = cover_shown() != COVER_NONE;
    bool want_weather = dark || shown == PAGE_HOME || shown == PAGE_WEATHER || f->zone_due ||
                        settings_zone(f->cfg.settings)[0] == '\0';
    bool want_stocks = !dark && (shown == PAGE_HOME || shown == PAGE_STOCKS);
    bool want_flights = !dark && (shown == PAGE_FLIGHTS || (shown == PAGE_HOME && f->cfg.settings->v.home_plane_on != 0));
    uint32_t now = now_ms(f);
    bool first = f->page < 0;
    if (shown != f->page || want_weather != f->want_weather || want_stocks != f->want_stocks || want_flights != f->want_flights) {
        f->page = shown;
        f->want_weather = want_weather;
        f->want_stocks = want_stocks;
        f->want_flights = want_flights;
        f->page_since = now;
        f->settled = false;
        if (!want_weather) {
            (void)sched_pause(net, f->weather_job, true);
            pages_set_fetching(PAGES_FEED_WEATHER, false, now);
        }
        if (!want_stocks) {
            (void)sched_pause(net, f->stocks_job, true);
            pages_set_fetching(PAGES_FEED_STOCKS, false, now);
        }
        if (!want_flights) {
            (void)sched_pause(net, f->flights_job, true);
            (void)sched_pause(net, f->details_job, true);
            pages_set_fetching(PAGES_FEED_FLIGHTS, false, now);
        }
    }
    if (!f->settled && (first || now - f->page_since >= FEEDS_SETTLE_MS)) {
        f->settled = true;
        (void)sched_pause(net, f->weather_job, !want_weather);
        (void)sched_pause(net, f->stocks_job, !want_stocks);
        (void)sched_pause(net, f->flights_job, !want_flights);
        (void)sched_pause(net, f->details_job, !want_flights);
        pages_set_fetching(PAGES_FEED_WEATHER, want_weather, now);
        pages_set_fetching(PAGES_FEED_STOCKS, want_stocks, now);
        pages_set_fetching(PAGES_FEED_FLIGHTS, want_flights, now);
        /* The page's own data goes before the cards of Home. */
        (void)sched_set_priority(net, f->weather_job, shown == PAGE_WEATHER ? SCHED_PRIO_HIGH : SCHED_PRIO_NORMAL);
        (void)sched_set_priority(net, f->stocks_job, shown == PAGE_STOCKS ? SCHED_PRIO_HIGH : SCHED_PRIO_NORMAL);
    }
}

void feeds_poll(feeds_t *f)
{
    if (f->location_changed && !f->own_place) {
        (void)feeds_location(f);
    }
    take_found_place(f);
    take_zone(f);
    place_t home;
    weather_fetch_get_place(&f->weather, &home);
    /* No planes of the default place while home is still unknown. */
    if ((f->cfg.settings->have_place || f->own_place) && flights_fetch_set_place(&f->flights, home.latitude, home.longitude)) {
        (void)sched_trigger(f->cfg.net, f->flights_job, now_ms(f));   /* the radar follows the weather place */
    }
    gate(f);
}

void feeds_refresh(feeds_t *f)
{
    const int jobs[] = {f->weather_job, f->stocks_job, f->flights_job, f->details_job};
    for (size_t i = 0; i < sizeof jobs / sizeof jobs[0]; i++) {
        (void)sched_trigger(f->cfg.net, jobs[i], now_ms(f));
    }
}

bool feeds_refresh_page(feeds_t *f, pages_feed_t feed)
{
    if (feed != PAGES_FEED_WEATHER && feed != PAGES_FEED_STOCKS) {
        return false;
    }
    int      job = feed == PAGES_FEED_WEATHER ? f->weather_job : f->stocks_job;
    uint32_t now = now_ms(f);
    if (!sched_is_enabled(f->cfg.net, job) || sched_backing_off(f->cfg.net, job, now)) {
        return false;
    }
    if (feed == PAGES_FEED_STOCKS) {
        stocks_fetch_force(&f->stocks);
    }
    f->refresh_runs[feed] = sched_trigger_run(f->cfg.net, job, now);
    return true;
}

bool feeds_page_refreshing(feeds_t *f, pages_feed_t feed)
{
    if (feed == PAGES_FEED_WEATHER) {
        return sched_runs(f->cfg.net, f->weather_job) < f->refresh_runs[feed];
    }
    if (feed != PAGES_FEED_STOCKS || !stocks_fetch_pending(&f->stocks)) {
        return false;
    }
    /* A list takes a run for each call; one that failed ends the wait. */
    net_result_t last;
    return sched_runs(f->cfg.net, f->stocks_job) < f->refresh_runs[feed] || !sched_last(f->cfg.net, f->stocks_job, &last) ||
           net_succeeded(last) || last.status == NET_CANCELLED;
}

void feeds_reconnected(feeds_t *f)
{
    (void)sched_trigger(f->cfg.net, f->geo_job, now_ms(f));   /* another network may be another place */
    feeds_refresh(f);
}

void feeds_stock_selected(feeds_t *f, const char *symbol)
{
    stocks_fetch_set_focus(&f->stocks, symbol);
}
