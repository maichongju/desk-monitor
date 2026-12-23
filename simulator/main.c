/* PC simulator: SDL2 window (mouse = touch) running the shared UI shell and app code. */
#define LOG_TAG "sim"

#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "buildinfo.h"
#include "clock_sim.h"
#include "layout.h"
#include "manual_clock.h"
#include "mock_agent.h"
#include "random_sim.h"
#include "system/pairing.h"
#include "system/pclink.h"
#include "version.h"
#include "hal_sim.h"
#include "http_sim.h"
#include "tls_sim.h"
#include "log_sim.h"
#include "base/lockutil.h"
#include "base/logger.h"
#include "lvgl.h"
#include "records.h"
#include "base/scheduler.h"
#include "settings.h"
#include "settings_page.h"
#include "shell.h"
#include "pages.h"
#include "parts_screen.h"
#include "sim_panel.h"
#include "base/store.h"
#include "place/ipgeo.h"
#include "stocks/stock_search.h"
#include "stocks/stocks_fetch.h"
#include "stocks_page.h"
#include "stocks_presets.h"
#include "flights/flights_fetch.h"
#include "printer_page.h"
#include "printer/plate_pic.h"
#include "printer/printer_link.h"
#include "flights_presets.h"
#include "printer_presets.h"
#include "printer/printer_setup.h"
#include "printer/printer_setup_api.h"
#include "flights_page.h"
#include "weather/weather_fetch.h"
#include "webapi.h"
#include "websrv_sim.h"
#include "weather_presets.h"
#include "wifi.h"
#include "wifi_sim.h"
#ifdef DASH_DEV_BUILD
#include "pages.h"
#include "system/devstats.h"
#endif

constexpr int SIM_W = LAYOUT_SCREEN_W;
constexpr int SIM_H = LAYOUT_SCREEN_H;

static volatile int g_quit;

static uint32_t tick_cb(void)
{
    return SDL_GetTicks();
}

#ifdef DASH_DEV_BUILD
/* Developer statistics: LVGL says when a refresh starts and ends, and the time between is the render time. The
 * simulator has no heap figure, so the top bar readout shows no memory here. */
static devstats_t g_dev;
static uint64_t   g_frame_start;

static void dev_refr_start(lv_event_t *e)
{
    (void)e;
    g_frame_start = SDL_GetPerformanceCounter();
}

static void dev_refr_ready(lv_event_t *e)
{
    (void)e;
    uint64_t ticks = SDL_GetPerformanceCounter() - g_frame_start;
    devstats_frame(&g_dev, (uint32_t)(ticks * 1'000'000 / SDL_GetPerformanceFrequency()));
}
#endif

/* ---- stand-in providers: the real ones arrive with their milestones ---- */

/* --printer-link-mock n: a state of the printer link, for pictures of Settings, Printer and the Printer page. The setup gets
 * made-up credentials in memory only (nothing is saved) and the real link does not run. */
constexpr int LINK_MOCK_COUNT = 7;
static const char *const LINK_MOCK_NAMES[LINK_MOCK_COUNT] = {"looking for the printer", "choose from three", "no printer on the account",
                                                            "cannot reach Bambu",     "sign in again",     "one printer",
                                                            "not set up"};

static void link_mock(int n, printer_setup_t *setup, store_t *store, uint32_t now)
{
    static const printer_device_t DEV[3] = {{"22E8AA000000001", "P2S", "P2S", true},
                                            {"00M0AA304104412", "Office X1C", "X1 Carbon", false},
                                            {"0309AA120100907", "Garage A1 mini", "A1 mini", false}};
    printer_link_rec_t lr = {};
    switch (n) {
    case 0: lr.state = PRINTER_LINK_FINDING; break;
    case 1: lr.state = PRINTER_LINK_CHOOSE; lr.count = 3; memcpy(lr.dev, DEV, sizeof DEV); break;
    case 2: lr.state = PRINTER_LINK_NO_PRINTER; break;
    case 3: lr.state = PRINTER_LINK_UNREACHABLE; break;
    case 4: lr.state = PRINTER_LINK_REFUSED; lr.count = 1; lr.dev[0] = DEV[0]; break;
    case 5: lr.state = PRINTER_LINK_ONLINE; lr.count = 1; lr.dev[0] = DEV[0]; break;
    default: lr.state = PRINTER_LINK_OFF; break;
    }
    if (n != 6) {
        printer_creds_t c = {.set = true, .added = 1'794'000'000u};
        snprintf(c.token, sizeof c.token, "AQC-made-up-for-the-picture-not-a-token-0123456789012345678901234567890123456789");
        if (n >= 2) {
            snprintf(c.serial, sizeof c.serial, "%s", DEV[0].serial);
            snprintf(c.name, sizeof c.name, "%s", DEV[0].name);
        }
        setup->creds = c;
    }
    (void)store_publish(store, STORE_PRINTER_LINK, &lr, sizeof lr, SRC_LIVE, now);
    LOG_I("mock printer link: %s", LINK_MOCK_NAMES[n]);
}

constexpr uint32_t PAGE_SETTLE_MS = 400;   /* a page must stay this long before its fetch jobs start: a swipe through starts none */
constexpr int NET_WORKERS = 2;   /* worker threads of the net manager; the board's memory sets its own number */

static uint32_t sim_now(void)
{
    return hal_sim_clock()->now_ms(hal_sim_clock()->ctx);
}

/* The web page (web/index.html, compiled in by CMake) and the glue between the socket server and the API. The
 * server is polled from the main loop, so a request runs on the UI thread like a touch does. */
extern const unsigned char web_page[];
extern const unsigned long web_page_len;
extern const unsigned char printer_setup_page[];   /* web/printer-setup.html, served at /printer-setup */
extern const unsigned long printer_setup_page_len;

typedef struct {
    settings_t      *settings;
    printer_setup_t *printer;
} web_ctx_t;

static int web_handler(void *ctx, const char *method, const char *path, const char *body, size_t body_len, char *out, size_t cap)
{
    web_ctx_t *w = ctx;
    int        status = printer_setup_api_handle(w->printer, method, path, body, body_len, out, cap);   /* 0: not its path */
    return status != 0 ? status : webapi_handle(w->settings, method, path, body, body_len, SDL_GetTicks(), out, cap);
}

/* The time record: the PC's clock, or the manual clock (Settings > Time & place > Clock) when that is chosen.
 * A manual clock that was never set publishes an unknown time, so the bar shows "--:--" until it is. */
typedef struct {
    store_t        *store;
    settings_t     *settings;
    manual_clock_t *manual;
} time_src_t;

static bool time_provider(void *user)
{
    time_src_t *src = user;
    time_rec_t  t;
    if (src->settings->v.clock_manual) {
        wall_time_t w;
        t = (time_rec_t){.hour = -1};   /* not set yet: "--:--" */
        if (manual_clock_get(src->manual, &w)) {
            t = (time_rec_t){.hour = (int8_t)w.hour, .minute = (int8_t)w.minute, .weekday = (int8_t)w.weekday,
                             .month = (int8_t)w.month, .day = (int8_t)w.day};
        }
    } else {
        time_t     tt = time(nullptr);
        struct tm *lt = localtime(&tt);
        t = (time_rec_t){.hour = (int8_t)lt->tm_hour, .minute = (int8_t)lt->tm_min, .weekday = (int8_t)lt->tm_wday,
                         .month = (int8_t)(lt->tm_mon + 1), .day = (int8_t)lt->tm_mday};
    }
    return store_publish(src->store, STORE_TIME, &t, sizeof t, SRC_LIVE, sim_now());
}

/* The PC link: the device code (pclink) talks through hal_pclink_t, to a mock agent by default or, with
 * --pc-link ws, to whatever connects to the web server's WebSocket at /ws (the real agent). */
static mock_agent_t mock_pc;
static pclink_t     pc_link;
static websrv_t     web;

/* ---- --swipe-test: drag left, then right, through the real mouse path (SDL events into LVGL's
 * input device) and check that the page followed. ---- */

typedef struct {
    int      step;
    uint32_t t0;
    int      x;
    bool     down;
    int      page_after_left, page_after_right;
    int      result;   /* -1 running, 0 pass, 1 fail */
} swipe_test_t;

static void push_mouse(Uint32 type, int x, int y)
{
    SDL_Event e = {};
    e.type = type;
    if (type == SDL_MOUSEMOTION) {
        e.motion.windowID = 1;
        e.motion.x = x;
        e.motion.y = y;
        e.motion.state = SDL_BUTTON_LMASK;
    } else {
        e.button.windowID = 1;
        e.button.button = SDL_BUTTON_LEFT;
        e.button.state = type == SDL_MOUSEBUTTONDOWN ? SDL_PRESSED : SDL_RELEASED;
        e.button.x = x;
        e.button.y = y;
    }
    SDL_PushEvent(&e);
}

/* One drag of `dx` pixels in 15 steps of 16 ms, starting at `t0`. Returns true when finished. */
static bool drag(swipe_test_t *st, uint32_t now, int x0, int dx)
{
    constexpr int STEPS = 15;
    constexpr int Y = 250;
    int k = (int)((now - st->t0) / 16);
    if (!st->down) {
        push_mouse(SDL_MOUSEBUTTONDOWN, x0, Y);
        st->down = true;
        st->x = x0;
        st->t0 = now;
        return false;
    }
    if (k <= STEPS) {
        int x = x0 + dx * k / STEPS;
        if (x != st->x) {
            push_mouse(SDL_MOUSEMOTION, x, Y);
            st->x = x;
        }
        return false;
    }
    push_mouse(SDL_MOUSEBUTTONUP, st->x, Y);
    st->down = false;
    return true;
}

static void swipe_test_step(swipe_test_t *st, uint32_t now)
{
    switch (st->step) {
    case 0:   /* let the first frames settle */
        if (now >= 600) {
            st->step = 1;
        }
        break;
    case 1:
        if (drag(st, now, 1000, -600)) {
            st->step = 2;
            st->t0 = now;
        }
        break;
    case 2:   /* wait for the scroll animation */
        if (now - st->t0 > 900) {
            st->page_after_left = shell_page();
            st->step = 3;
        }
        break;
    case 3:
        if (drag(st, now, 300, 600)) {
            st->step = 4;
            st->t0 = now;
        }
        break;
    case 4:
        if (now - st->t0 > 900) {
            st->page_after_right = shell_page();
            st->result = (st->page_after_left == 1 && st->page_after_right == 0) ? 0 : 1;
            printf("swipe test: left -> page %d (want 1), right -> page %d (want 0): %s\n",
                   st->page_after_left, st->page_after_right, st->result ? "FAIL" : "PASS");
            st->step = 5;
        }
        break;
    default:
        break;
    }
}

/* --tap ms x y: a short touch at that time and place, for checking a flow without a mouse. --longtap holds it. */
typedef struct {
    uint32_t ms;
    int      x, y;
    uint32_t hold_ms;   /* how long the touch lasts; a long press is about 800 */
    uint8_t  phase;   /* 0 waiting, 1 pressed, 2 done */
    int      dx, dy;   /* a drag: how far the touch moves while it lasts (--drag, --pull); 0 for a tap */
    int      last_k;
} tap_t;

static void tap_step(tap_t *taps, int count, uint32_t now)
{
    for (int i = 0; i < count; i++) {
        tap_t *t = &taps[i];
        if (t->phase == 0 && now >= t->ms) {
            push_mouse(SDL_MOUSEBUTTONDOWN, t->x, t->y);
            t->phase = 1;
        } else if (t->phase == 1 && now >= t->ms + t->hold_ms) {
            push_mouse(SDL_MOUSEBUTTONUP, t->x + t->dx, t->y + t->dy);
            t->phase = 2;
        } else if (t->phase == 1 && (t->dx != 0 || t->dy != 0)) {   /* a drag: 15 steps of 16 ms, as the swipe test does */
            int k = (int)((now - t->ms) / 16);
            k = k < 15 ? k : 15;
            if (k != t->last_k) {
                push_mouse(SDL_MOUSEMOTION, t->x + t->dx * k / 15, t->y + t->dy * k / 15);
                t->last_k = k;
            }
        }
    }
}

static void discard_lvgl_log(lv_log_level_t level, const char *buf)
{
    (void)level;
    (void)buf;
}

/* Ends LVGL. The windows go first: lv_deinit() would shut SDL down before it frees what the windows hold, which now and
 * then crashed on the way out. */
static void close_lvgl()
{
    for (lv_display_t *disp = lv_display_get_next(nullptr); disp != nullptr; disp = lv_display_get_next(nullptr)) {
        lv_display_delete(disp);
    }
    lv_sdl_quit();
    lv_deinit();
}

/* LVGL deletes a display's sys/top/bottom layers, which are not in its screen list, and warns "No screen
 * found" for each, both when its SDL driver handles a window close and in lv_deinit(). Nothing here is
 * wrong, so silence its log once we are quitting. */
static void request_quit()
{
    g_quit = 1;
    lv_log_register_print_cb(discard_lvgl_log);
}

/* Hotkeys, read straight from SDL so they work regardless of LVGL focus/groups. */
static int SDLCALL event_watch(void *userdata, SDL_Event *e)
{
    (void)userdata;
    if (e->type == SDL_MOUSEMOTION || e->type == SDL_MOUSEBUTTONUP) {
        /* While a button is held SDL keeps reporting the mouse outside the window, which LVGL warns
         * about on every event. A finger cannot leave the panel, so pin the point to its edge. */
        SDL_Window *win = SDL_GetWindowFromID(e->type == SDL_MOUSEMOTION ? e->motion.windowID
                                                                         : e->button.windowID);
        if (win) {
            int w, h;
            SDL_GetWindowSize(win, &w, &h);
            int32_t *x = e->type == SDL_MOUSEMOTION ? &e->motion.x : &e->button.x;
            int32_t *y = e->type == SDL_MOUSEMOTION ? &e->motion.y : &e->button.y;
            *x = *x < 0 ? 0 : (*x >= w ? w - 1 : *x);
            *y = *y < 0 ? 0 : (*y >= h ? h - 1 : *y);
        }
    }
    if (e->type == SDL_FINGERDOWN || e->type == SDL_FINGERMOTION || e->type == SDL_FINGERUP) {
        /* A touch screen reports 0..1 and SDL pins an edge drag to exactly 1.0, which LVGL maps to
         * one past the last pixel. Keep it just inside. */
        constexpr float MAX_NORM = 0.9995f;
        e->tfinger.x = e->tfinger.x > MAX_NORM ? MAX_NORM : (e->tfinger.x < 0 ? 0 : e->tfinger.x);
        e->tfinger.y = e->tfinger.y > MAX_NORM ? MAX_NORM : (e->tfinger.y < 0 ? 0 : e->tfinger.y);
    }
    if (e->type == SDL_QUIT) {
        request_quit();
    } else if (e->type == SDL_WINDOWEVENT && e->window.event == SDL_WINDOWEVENT_CLOSE &&
               e->window.windowID == 1) {
        request_quit();   /* closing the dashboard window ends the run; the controls window may close alone */
    } else if (e->type == SDL_KEYDOWN && !e->key.repeat) {
        if (e->key.keysym.sym == SDLK_q || e->key.keysym.sym == SDLK_ESCAPE) {
            request_quit();
        }
    }
    return 0;
}

/* ---- test controls: apply what the control panel (or the command line) selected ---- */

static uint32_t g_data_age_ms;   /* --data-age: the canned weather, stocks and stale printer arrived this long ago */

/* Live: the weather job fetches for the chosen place. Mock: the job is off and the chosen preset is
 * published as if it were a fresh fetch. */
static void publish_mock(store_t *store, int preset)
{
    const weather_preset_t *p = weather_preset(preset);
    weather_rec_t rec;
    if (!p) {
        return;
    }
    p->fill(&rec);
    if (store_publish(store, STORE_WEATHER, &rec, sizeof rec, SRC_LIVE, sim_now() - g_data_age_ms)) {
        LOG_I("mock weather: %s", p->name);
    }
}

/* Location: the place is the saved one (settings_get_place). Auto looks it up from the network address
 * and saves what it finds; Manual keeps what is saved. With nothing saved yet the weather job stays
 * off, so the page shows loading rather than a guess (Manual falls back to the preset list). A forced
 * --weather-place or a mock preset takes the place over, and the saved place is then left alone. */
typedef struct {
    settings_t      *settings;
    bool             place_forced;   /* --weather-place was given */
    int              geo_job;
    int              weather_job;
    sched_t         *sched;         /* the net manager */
    weather_fetch_t *weather;
    const hal_lock_t *lock;         /* guards pending and found: the lookup runs on a worker, the settings belong to the UI */
    bool             pending;       /* a place was found and is not applied yet */
    ipgeo_result_t   found;
} geo_link_t;

static bool geo_active(const geo_link_t *geo, const sim_ctl_t *ctl)
{
    return geo->settings->v.loc_auto != 0 && !ctl->mock && !geo->place_forced;
}

/* Points the weather job at the saved place; false when there is none. */
static bool use_saved_place(const geo_link_t *geo)
{
    place_info_t saved;
    if (!settings_get_place(geo->settings, &saved)) {
        return false;
    }
    weather_fetch_set_place(geo->weather, &saved.place);
    return true;
}

/* Runs on the worker that did the lookup: only hands the place over. The settings are not thread safe. */
static void on_geo_place(void *user, const ipgeo_result_t *found)
{
    geo_link_t *link = user;
    lock_take(link->lock);
    link->found = *found;
    link->pending = true;
    lock_give(link->lock);
}

/* The main loop applies a place the lookup found. */
static void geo_poll(geo_link_t *link)
{
    ipgeo_result_t found;
    lock_take(link->lock);
    bool have = link->pending;
    if (have) {
        found = link->found;
        link->pending = false;
    }
    lock_give(link->lock);
    if (!have) {
        return;
    }
    settings_set_place(link->settings, &found, sim_now());
    weather_fetch_set_place(link->weather, &found.place);
    sched_enable(link->sched, link->weather_job, true, sim_now());
    LOG_I("live weather for %s (from the network address)", found.place.name);
}

/* The stocks job follows the watchlist, the refresh interval and the extended-hours switch in the settings. */
typedef struct {
    settings_t     *settings;
    stocks_fetch_t *stocks;
    store_t        *store;
    int             mock;                       /* --stocks-mock, or -1 for live data */
    char            chosen[STOCK_SYMBOL_MAX];   /* on the Stocks page */
} stocks_link_t;

/* The canned prices follow the list and the chosen stock like the live ones. */
static void publish_mock_stocks(const stocks_link_t *link)
{
    static stocks_rec_t demo;
    const char *symbols[STOCKS_MAX];
    int n = settings_watch_count(link->settings);
    for (int i = 0; i < n; i++) {
        symbols[i] = settings_watch_symbol(link->settings, i);
    }
    if (link->mock >= 0 && stocks_preset_fill(link->mock, symbols, n, link->chosen, &demo)) {
        (void)store_publish(link->store, STORE_STOCKS, &demo, sizeof demo, SRC_LIVE, sim_now() - g_data_age_ms);
    }
}

static void apply_stocks(const stocks_link_t *link, bool list)
{
    const settings_t *s = link->settings;
    if (list) {
        const char *symbols[STOCKS_MAX];
        int n = settings_watch_count(s);
        for (int i = 0; i < n; i++) {
            symbols[i] = settings_watch_symbol(s, i);
        }
        stocks_fetch_set_list(link->stocks, symbols, (size_t)n);
    }
    stocks_fetch_set_extended(link->stocks, s->v.st_ext != 0);
    stocks_fetch_set_refresh(link->stocks, (uint32_t)s->v.st_refresh * 60'000u);
}

static void on_stock_selected(const char *symbol, void *user)
{
    stocks_link_t *link = user;
    snprintf(link->chosen, sizeof link->chosen, "%s", symbol);
    stocks_fetch_set_focus(link->stocks, symbol);
    publish_mock_stocks(link);
}

static void on_stocks_setting(const char *key, void *user)
{
    if (!strcmp(key, "st.list") || !strcmp(key, "st.refresh") || !strcmp(key, "st.ext")) {
        apply_stocks(user, !strcmp(key, "st.list"));
        publish_mock_stocks(user);
    }
}

/* The flights job follows the radius step and the units in the settings (the steps are kilometres in Metric). */
typedef struct {
    settings_t      *settings;
    flights_fetch_t *flights;
    sched_t         *sched;           /* the net manager, to run the positions job at once */
    int              positions_job;
} flights_link_t;

static bool g_flights_changed;   /* a canned flights record is published again at once, with the new radius */

static void apply_flights(const flights_link_t *link)
{
    if (flights_fetch_set_radius(link->flights, flights_radius_nm((int)link->settings->v.fl_radius, (int)link->settings->v.fl_units))) {
        (void)sched_trigger(link->sched, link->positions_job, sim_now());
    }
}

static void on_flights_setting(const char *key, void *user)
{
    if (!strcmp(key, "fl.radius") || !strcmp(key, "fl.units")) {
        g_flights_changed = true;
        apply_flights(user);
    }
}

/* Location switched between Auto and Manual, or the saved place changed (found, or picked in the city
 * search): the main loop applies it like a control panel change, which points the weather at it. */
static void on_location_setting(const char *key, void *user)
{
    if (!strcmp(key, "loc.auto") || !strcmp(key, "loc.place")) {
        ((sim_ctl_t *)user)->changed = true;
    }
}

static void apply_ctl(const sim_ctl_t *ctl, sched_t *sched, int weather_job, weather_fetch_t *weather,
                      store_t *store, geo_link_t *geo)
{
    hal_sim_http_set_offline(ctl->offline);
    bool auto_place = geo_active(geo, ctl);
    if (sched_is_enabled(sched, geo->geo_job) != auto_place) {
        sched_enable(sched, geo->geo_job, auto_place, sim_now());   /* enabling looks again, like a Wi-Fi join */
    }
    if (ctl->mock) {
        sched_enable(sched, weather_job, false, sim_now());
        publish_mock(store, ctl->preset);
        return;
    }
    if (auto_place || !geo->place_forced) {
        bool have = use_saved_place(geo);
        if (auto_place || have) {
            sched_enable(sched, weather_job, have, sim_now());
            if (have) {
                (void)sched_trigger(sched, weather_job, sim_now());   /* the place may have changed: fetch for it now */
                LOG_I("live weather for the saved place%s", ctl->offline ? " (network offline)" : "");
            }
            return;
        }
    }
    const place_t *place = sim_place(ctl->place);
    if (place) {
        weather_fetch_set_place(weather, place);
        LOG_I("live weather for %s%s", place->name, ctl->offline ? " (network offline)" : "");
    }
    sched_enable(sched, weather_job, true, sim_now());
}

/* Refresh in the pull-down menu: every feed at once; canned data arrives anew. */
typedef struct {
    sched_t         *net;
    store_t         *store;
    const sim_ctl_t *ctl;
    int              jobs[4];
    const stocks_link_t *stocks;
} refresh_link_t;

static void on_refresh(void *user)
{
    refresh_link_t *link = user;
    g_data_age_ms = 0;
    for (size_t i = 0; i < sizeof link->jobs / sizeof link->jobs[0]; i++) {
        (void)sched_trigger(link->net, link->jobs[i], sim_now());
    }
    if (link->ctl->mock) {
        publish_mock(link->store, link->ctl->preset);
    }
    publish_mock_stocks(link->stocks);
}

/* --focus: the timer as it is some time after it was started. */
static bool start_focus(focus_t *f, const char *how)
{
    if (strcmp(how, "run") != 0 && strcmp(how, "paused") != 0 && strcmp(how, "done") != 0) {
        return false;
    }
    if (!strcmp(how, "done")) {
        f->done = true;
        return true;
    }
    focus_toggle(f, lv_tick_get());
    f->remaining_ms = f->remaining_ms * 7 / 10;
    if (!strcmp(how, "paused")) {
        focus_toggle(f, lv_tick_get());
    }
    return true;
}

/* Save an LVGL snapshot as a 32-bit BMP. `dark` is how strong the shell's black overlay is, which lies on a layer the
 * snapshot leaves out. */
static int save_screenshot(lv_obj_t *screen, const char *path, lv_opa_t dark)
{
    lv_draw_buf_t *snap = lv_snapshot_take(screen, LV_COLOR_FORMAT_ARGB8888);
    if (!snap) {
        fprintf(stderr, "snapshot failed\n");
        return -1;
    }
    uint32_t w = snap->header.w, h = snap->header.h, stride = snap->header.stride;
    FILE *fp = fopen(path, "wb");
    if (!fp) {
        fprintf(stderr, "cannot open %s\n", path);
        lv_draw_buf_destroy(snap);
        return -1;
    }
    uint32_t data_size = w * h * 4;
    for (size_t i = 0; dark > 0 && i < (size_t)stride * h; i++) {
        if (i % 4 != 3) {
            snap->data[i] = (uint8_t)(snap->data[i] * (255 - dark) / 255);
        }
    }
    uint8_t hdr[54] = {'B', 'M'};
    uint32_t file_size = 54 + data_size, off = 54, dib = 40;
    int32_t bw = (int32_t)w, bh = -(int32_t)h; /* top-down */
    uint16_t planes = 1, bpp = 32;
    memcpy(hdr + 2, &file_size, 4);
    memcpy(hdr + 10, &off, 4);
    memcpy(hdr + 14, &dib, 4);
    memcpy(hdr + 18, &bw, 4);
    memcpy(hdr + 22, &bh, 4);
    memcpy(hdr + 26, &planes, 2);
    memcpy(hdr + 28, &bpp, 2);
    memcpy(hdr + 34, &data_size, 4);
    fwrite(hdr, 1, sizeof hdr, fp);
    for (uint32_t y = 0; y < h; y++) {
        fwrite((const uint8_t *)snap->data + (size_t)y * stride, 1, (size_t)w * 4, fp);
    }
    fclose(fp);
    lv_draw_buf_destroy(snap);
    printf("screenshot saved: %s\n", path);
    return 0;
}

/* --parts n: the shared parts of version 2 (parts_screen.h). It runs on its own, without settings, network or pages. The arrow keys
 * change the sheet; the line printed at the end says how much was marked to be drawn again, which is what costs time on the board. */
typedef struct {
    uint32_t pixels, largest;   /* since the first second was over */
} parts_drawn_t;

static void parts_invalidated(lv_event_t *e)
{
    parts_drawn_t *drawn = lv_event_get_user_data(e);
    const lv_area_t *area = lv_event_get_param(e);
    uint32_t size = lv_area_get_size(area);
    drawn->pixels += size;
    drawn->largest = LV_MAX(drawn->largest, size);
}

/* --drawn: every pixel counts once, however many of the marked areas it lies in. */
static uint8_t g_drawn[SIM_H][SIM_W];

static void page_invalidated(lv_event_t *e)
{
    const lv_area_t *a = lv_event_get_param(e);
    for (int y = LV_MAX(a->y1, 0); y <= LV_MIN(a->y2, SIM_H - 1); y++) {
        for (int x = LV_MAX(a->x1, 0); x <= LV_MIN(a->x2, SIM_W - 1); x++) {
            g_drawn[y][x] = 1;
        }
    }
}

static void log_drawn_pixels(void)
{
    unsigned page = 0, bar = 0;
    for (int y = 0; y < SIM_H; y++) {
        for (int x = 0; x < SIM_W; x++) {
            *(y < GRID_TOP ? &bar : &page) += g_drawn[y][x];
        }
    }
    memset(g_drawn, 0, sizeof g_drawn);
    LOG_I("drawn: %u pixels of the page and %u of the title bar in the last second", page, bar);
}

static int run_parts(int sheet, const char *shot_path, uint32_t shot_after_ms, uint32_t exit_after_ms, tap_t *taps,
                     int tap_count)
{
    lv_init();
    lv_tick_set_cb(tick_cb);
    lv_display_t *disp = lv_sdl_window_create(SIM_W, SIM_H);
    lv_sdl_mouse_create();
    SDL_AddEventWatch(event_watch, nullptr);
    parts_drawn_t drawn = {};
    int shown = -1, result = 0;
    bool counting = false;
    uint32_t next_tick = SDL_GetTicks() + 1000, start = SDL_GetTicks();
    while (!g_quit) {
        uint32_t now = SDL_GetTicks();
        const Uint8 *keys = SDL_GetKeyboardState(nullptr);
        static bool held;
        int step = keys[SDL_SCANCODE_RIGHT] - keys[SDL_SCANCODE_LEFT];
        if (step != 0 && !held) {
            sheet = (sheet + step + PARTS_SHEETS) % PARTS_SHEETS;
        }
        held = step != 0;
        if (sheet != shown) {
            shown = sheet;
            parts_screen_show(sheet);
            char title[80];
            snprintf(title, sizeof title, "Parts %d of %d: %s", sheet, PARTS_SHEETS - 1, parts_screen_name(sheet));
            lv_sdl_window_set_title(disp, title);
        }
        if ((int32_t)(now - next_tick) >= 0) {
            parts_screen_tick();
            next_tick += 1000;
        }
        if (!counting && now - start > 900) {
            counting = true;
            lv_display_add_event_cb(disp, parts_invalidated, LV_EVENT_INVALIDATE_AREA, &drawn);
        }
        tap_step(taps, tap_count, now);
        uint32_t wait = lv_timer_handler();
        SDL_Delay(LV_CLAMP(2, wait, 16));
        if (shot_path != nullptr && now - start >= shot_after_ms) {
            lv_refr_now(nullptr);
            result = save_screenshot(lv_screen_active(), shot_path, 0) == 0 ? 0 : 1;
            g_quit = 1;
        }
        if (exit_after_ms != 0 && now >= exit_after_ms) {
            g_quit = 1;
        }
    }
    uint32_t counted = SDL_GetTicks() - start - 900;
    if (counting && counted > 0) {
        printf("parts: %s: %u pixels marked to be drawn again per second, largest area %u of %d\n", parts_screen_name(shown),
               (unsigned)((uint64_t)drawn.pixels * 1000 / counted), (unsigned)drawn.largest, SIM_W * SIM_H);
    }
    SDL_DelEventWatch(event_watch, nullptr);
    lv_log_register_print_cb(discard_lvgl_log);
    close_lvgl();
    return result;
}

int main(int argc, char **argv)
{
    const char *shot_path = nullptr;
    const char *settings_path = "sim_settings.ini";
    const char *log_path = nullptr;   /* default: dash_sim.log next to the executable */
    bool pc_link_ws = false;          /* --pc-link ws: the real agent over the WebSocket instead of the mock */
    bool printer_setup_open_at_start = false;   /* --printer-setup-open: start with the printer setup window open */
    bool pair_open = false;           /* --pair-open: start with the pairing window open (its code is logged) */
    int web_port = 8080;              /* the web page, on localhost only; 0 turns it off */
    bool log_debug = true;   /* the simulator is a debugging tool; --quiet drops the debug lines */
    uint32_t shot_after_ms = 1500, exit_after_ms = 0;
    int page = 0;
    int parts = -1;   /* --parts: the sheet of the parts screen */
    bool offline = false, panel = true, place_forced = false;
    sim_ctl_t ctl = {};
    uint32_t offline_after_ms = 0, weather_max_age_ms = WEATHER_MAX_AGE_MS;
    int stocks_mock = -1, stock_select = 0, flights_mock = -1, printer_mock = -1;
    const char *printer_pic_path = nullptr;
    int link_mock_n = -1;   /* --printer-link-mock: a canned state of the printer link, for screenshots */
    const char *flight_select = nullptr;
    bool log_drawn = false;   /* --drawn: log every second how much was marked to be drawn again */
    bool stocks_edit = false, stocks_add = false;
    const char *stocks_add_text = nullptr;
    const char *focus_how = nullptr;   /* --focus run, paused or done */
    bool bedside = false;              /* --bedside: start with the bedside clock, inside its hours */
    bool show_popup = false, show_settings = false, swipe_test = false;
    int settings_cat = -1;
    const char *settings_picker = nullptr;
    bool settings_set_time = false;
    wall_time_t manual_start_body, *manual_start = nullptr;
    const char *settings_city = nullptr, *settings_wifi = nullptr;
    bool wifi_off = false, wifi_other = false;
    swipe_test_t swipe = {.result = -1};
    tap_t taps[16];
    int tap_count = 0;

    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--page") && i + 1 < argc) {
            page = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "--parts") && i + 1 < argc) {
            parts = atoi(argv[++i]);
            if (parts < 0 || parts >= PARTS_SHEETS) {
                fprintf(stderr, "--parts wants 0..%d\n", PARTS_SHEETS - 1);
                return 2;
            }
        } else if (!strcmp(argv[i], "--shade") || !strcmp(argv[i], "--popup")) {
            show_popup = true;
        } else if (!strcmp(argv[i], "--settings")) {
            show_settings = true;
        } else if (!strcmp(argv[i], "--settings-cat") && i + 1 < argc) {
            show_settings = true;
            settings_cat = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "--settings-picker") && i + 1 < argc) {
            show_settings = true;
            settings_picker = argv[++i];
        } else if (!strcmp(argv[i], "--settings-set-time")) {   /* the Set time screen (needs --manual-time or Clock Manual) */
            show_settings = true;
            settings_set_time = true;
        } else if (!strcmp(argv[i], "--manual-time") && i + 1 < argc) {   /* start the manual clock, "2026-11-04T14:07" */
            wall_time_t w = {};
            if (sscanf(argv[++i], "%d-%d-%dT%d:%d", &w.year, &w.month, &w.day, &w.hour, &w.minute) == 5 &&
                manual_clock_valid(&w)) {
                manual_start_body = w;
                manual_start = &manual_start_body;
            }
        } else if (!strcmp(argv[i], "--settings-city") && i + 1 < argc) {
            show_settings = true;
            settings_city = argv[++i];
        } else if (!strcmp(argv[i], "--settings-wifi-join") && i + 1 < argc) {   /* the password screen of a listed network */
            show_settings = true;
            settings_wifi = argv[++i];
        } else if (!strcmp(argv[i], "--settings-wifi-other")) {   /* the hidden-network screen */
            show_settings = true;
            wifi_other = true;
        } else if (!strcmp(argv[i], "--wifi-empty")) {   /* a scan finds nothing */
            hal_sim_wifi_empty();
        } else if (!strcmp(argv[i], "--wifi-off")) {   /* the fake radio starts without a connection */
            wifi_off = true;
        } else if (!strcmp(argv[i], "--tap") && i + 3 < argc && tap_count < 16) {
            taps[tap_count++] = (tap_t){.ms = (uint32_t)atoi(argv[i + 1]), .x = atoi(argv[i + 2]), .y = atoi(argv[i + 3]), .hold_ms = 80};
            i += 3;
        } else if (!strcmp(argv[i], "--drag") && i + 4 < argc && tap_count < 16) {
            taps[tap_count++] = (tap_t){.ms = (uint32_t)atoi(argv[i + 1]), .x = atoi(argv[i + 2]), .y = atoi(argv[i + 3]), .hold_ms = 300,
                                        .dx = atoi(argv[i + 4])};
            i += 4;
        } else if (!strcmp(argv[i], "--pull") && i + 4 < argc && tap_count < 16) {   /* the same up or down */
            taps[tap_count++] = (tap_t){.ms = (uint32_t)atoi(argv[i + 1]), .x = atoi(argv[i + 2]), .y = atoi(argv[i + 3]), .hold_ms = 300,
                                        .dy = atoi(argv[i + 4])};
            i += 4;
        } else if (!strcmp(argv[i], "--data-age") && i + 1 < argc) {
            g_data_age_ms = (uint32_t)atoi(argv[++i]) * 60'000;
        } else if (!strcmp(argv[i], "--pc-mock") && i + 1 < argc) {
            ctl.pc_mode = atoi(argv[++i]);
            if (ctl.pc_mode < 0 || ctl.pc_mode >= MOCK_AGENT_MODE_COUNT) {
                fprintf(stderr, "--pc-mock wants 0..%d\n", MOCK_AGENT_MODE_COUNT - 1);
                return 2;
            }
        } else if (!strcmp(argv[i], "--focus") && i + 1 < argc) {
            focus_how = argv[++i];
        } else if (!strcmp(argv[i], "--bedside")) {
            bedside = true;
        } else if (!strcmp(argv[i], "--longtap") && i + 3 < argc && tap_count < 16) {
            taps[tap_count++] = (tap_t){.ms = (uint32_t)atoi(argv[i + 1]), .x = atoi(argv[i + 2]), .y = atoi(argv[i + 3]), .hold_ms = 900};
            i += 3;
        } else if (!strcmp(argv[i], "--offline")) {
            offline = true;
        } else if (!strcmp(argv[i], "--no-panel")) {
            panel = false;
        } else if (!strcmp(argv[i], "--stocks-mock") && i + 1 < argc) {
            stocks_mock = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "--stock-select") && i + 1 < argc) {
            stock_select = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "--flights-mock") && i + 1 < argc) {
            flights_mock = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "--printer-pic") && i + 1 < argc) {
            printer_pic_path = argv[++i];
        } else if (!strcmp(argv[i], "--printer-link-mock") && i + 1 < argc) {
            link_mock_n = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "--printer-mock") && i + 1 < argc) {
            printer_mock = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "--drawn")) {
            log_drawn = true;
        } else if (!strcmp(argv[i], "--flight-select") && i + 1 < argc) {
            flight_select = argv[++i];
        } else if (!strcmp(argv[i], "--weather-mock") && i + 1 < argc) {
            ctl.mock = true;
            ctl.preset = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "--weather-place") && i + 1 < argc) {
            ctl.place = atoi(argv[++i]);
            place_forced = true;
        } else if (!strcmp(argv[i], "--offline-after") && i + 1 < argc) {
            offline_after_ms = (uint32_t)atoi(argv[++i]);
        } else if (!strcmp(argv[i], "--weather-max-age") && i + 1 < argc) {
            weather_max_age_ms = (uint32_t)atoi(argv[++i]);
        } else if (!strcmp(argv[i], "--stocks-edit")) {
            stocks_edit = true;
        } else if (!strcmp(argv[i], "--stocks-add")) {   /* the Add stock screen; an optional text is typed and searched */
            stocks_add = true;
            if (i + 1 < argc && argv[i + 1][0] != '-') {
                stocks_add_text = argv[++i];
            }
        } else if (!strcmp(argv[i], "--swipe-test")) {
            swipe_test = true;
        } else if (!strcmp(argv[i], "--settings-file") && i + 1 < argc) {
            settings_path = argv[++i];
        } else if (!strcmp(argv[i], "--printer-setup-open")) {
            printer_setup_open_at_start = true;
        } else if (!strcmp(argv[i], "--pair-open")) {
            pair_open = true;
        } else if (!strcmp(argv[i], "--pc-link") && i + 1 < argc) {
            const char *which = argv[++i];
            if (!strcmp(which, "ws")) {
                pc_link_ws = true;
            } else if (strcmp(which, "mock")) {
                printf("--pc-link takes mock or ws\n");
                return 1;
            }
        } else if (!strcmp(argv[i], "--web-port") && i + 1 < argc) {
            web_port = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "--log-file") && i + 1 < argc) {
            log_path = argv[++i];
        } else if (!strcmp(argv[i], "--debug")) {
            log_debug = true;
        } else if (!strcmp(argv[i], "--quiet")) {
            log_debug = false;
        } else if (!strcmp(argv[i], "--screenshot") && i + 1 < argc) {
            shot_path = argv[++i];
        } else if (!strcmp(argv[i], "--shot-after") && i + 1 < argc) {
            shot_after_ms = (uint32_t)atoi(argv[++i]);
        } else if (!strcmp(argv[i], "--exit-after") && i + 1 < argc) {
            exit_after_ms = (uint32_t)atoi(argv[++i]);
        } else {
            printf("Usage: %s [--parts 0..13] [--page 0..3] [--shade] [--settings] [--settings-file path]\n"
                   "          [--settings-wifi-join ssid] [--settings-wifi-other] [--wifi-off] [--wifi-empty]\n"
                   "          [--swipe-test] [--offline] [--offline-after ms] [--weather-max-age ms]\n"
                   "          [--no-panel] [--weather-mock n] [--weather-place n] [--quiet]\n"
                   "          [--pc-mock 0..7] [--data-age min] [--focus run|paused|done] [--bedside]\n"
                   "          [--tap ms x y] [--longtap ms x y] [--drag ms x y dx] [--pull ms x y dy]\n"
                   "          [--stocks-mock 0..7] [--stock-select n] [--flights-mock 0..8] [--printer-mock 0..25] [--printer-link-mock 0..6] [--printer-pic file.png] [--flight-select callsign] [--stocks-edit] [--stocks-add [text]] [--web-port n (0 = off, default 8080)] [--pc-link mock|ws] [--pair-open] [--screenshot out.bmp [--shot-after ms]] [--exit-after ms] [--drawn]\n",
                   argv[0]);
            return strcmp(argv[i], "--help") ? 1 : 0;
        }
    }

    if (parts >= 0) {
        return run_parts(parts, shot_path, shot_after_ms, exit_after_ms, taps, tap_count);
    }

    /* Logging: console plus a file, one file per run. */
    static hal_sim_log_file_t log_file;
    char default_log[600];
    if (!log_path) {
        char *base = SDL_GetBasePath();
        snprintf(default_log, sizeof default_log, "%sdash_sim.log", base ? base : "");
        SDL_free(base);
        log_path = default_log;
    }
    logger_set_lock(hal_sim_lock_new());   /* the net workers log too */
    logger_set_clock(tick_cb);
    logger_set_level(log_debug ? HAL_LOG_DEBUG : HAL_LOG_INFO);
    logger_add_sink(hal_sim_log_console());
    if (hal_sim_log_file_open(&log_file, log_path)) {
        logger_add_sink(&log_file.sink);
    } else {
        LOG_W("cannot open log file %s", log_path);
    }
    LOG_I("Smart Dashboard simulator, version %s, %s build", DASH_VERSION, DASH_BUILD_TYPE);
    LOG_I("compiler %s, LVGL %d.%d.%d, SDL %d.%d.%d", DASH_COMPILER, LVGL_VERSION_MAJOR, LVGL_VERSION_MINOR,
          LVGL_VERSION_PATCH, SDL_MAJOR_VERSION, SDL_MINOR_VERSION, SDL_PATCHLEVEL);
    LOG_I("screen %dx%d, log file %s", SIM_W, SIM_H, log_path);

    static hal_sim_kv_t kv;
    static settings_t settings;
    hal_sim_kv_open(&kv, settings_path);
    kv.lock = hal_sim_lock_new();   /* the printer link reads its sign-in from a worker */
    printer_creds_set_lock(hal_sim_lock_new());   /* and the owner changes it from here */
    settings_init(&settings, &kv.kv);
    static pairing_t pairing;   /* which PC agent may do more than send numbers (settings_path keeps it across runs) */
    pairing_init(&pairing, &(pairing_cfg_t){.kv = &kv.kv, .clock = hal_sim_clock(), .random = hal_sim_random()});
    static printer_setup_t printer_setup;   /* the Bambu sign-in and serial, kept in the same storage as the pairing */
    printer_setup_init(&printer_setup, &(printer_setup_cfg_t){.kv = &kv.kv, .clock = hal_sim_clock(), .random = hal_sim_random()});
    if (printer_setup_open_at_start && printer_setup_open(&printer_setup)) {
        LOG_I("printer setup window open, code %s", printer_setup_code(&printer_setup));   /* the simulator may log it; the device never does */
    }
    if (pair_open && pairing_open(&pairing)) {
        LOG_I("pairing window open, code %s", pairing_code(&pairing));   /* the simulator may log it; the device never does */
    }

    /* Data store and scheduler. The simulator has no tasks, so the main loop steps the scheduler. */
    static store_t store;
    static time_rec_t time_body;
    static telemetry_t sys_body;
    static weather_rec_t weather_body;
    static stocks_rec_t stocks_body;
    static flights_rec_t flights_body;
    static printer_rec_t printer_body;
    static printer_link_rec_t printer_link_body;
    static uint8_t device_body[1];   /* its real body arrives with the device status work */
    store_init(&store, hal_sim_lock_new());   /* the net workers publish, the UI reads */
#ifdef DASH_DEV_BUILD
    static dev_rec_t dev_body;
    if (!store_bind(&store, STORE_DEV, &dev_body, sizeof dev_body, 3 * DEV_PERIOD_MS)) {
        LOG_E("cannot bind the developer record");
        return 1;
    }
    devstats_init(&g_dev, &store, sim_now());
#endif
    bool bound = store_bind(&store, STORE_TIME, &time_body, sizeof time_body, 3'000) &&
                 store_bind(&store, STORE_SYS, &sys_body, sizeof sys_body, TELEMETRY_STALE_AFTER_MS) &&
                 store_bind(&store, STORE_WEATHER, &weather_body, sizeof weather_body, weather_max_age_ms) &&
                 store_bind(&store, STORE_STOCKS, &stocks_body, sizeof stocks_body, STOCKS_MAX_AGE_MS) &&
                 store_bind(&store, STORE_FLIGHTS, &flights_body, sizeof flights_body, FLIGHTS_MAX_AGE_MS) &&
                 store_bind(&store, STORE_PRINTER, &printer_body, sizeof printer_body, PRINTER_MAX_AGE_MS) &&
                 store_bind(&store, STORE_PRINTER_LINK, &printer_link_body, sizeof printer_link_body, 86'400'000) &&
                 store_bind(&store, STORE_DEVICE, device_body, sizeof device_body, 60'000);
    if (!bound) {
        LOG_E("cannot bind store records");
        return 1;
    }

    static sched_t sched;   /* the cheap local jobs (time, PC link): stepped by the main loop, which also polls the web server they use */
    sched_init(&sched, nullptr);
    static sched_t net;     /* the net manager: every job that waits on the network, run by worker threads in priority order */
    sched_init(&net, hal_sim_lock_new());
    net.idle_wait_ms = 100;   /* a triggered job starts within 100 ms */
    web.listener = -1;
    if (web_port > 0 && web_port < 65536) {
        static web_ctx_t web_ctx;
        web_ctx = (web_ctx_t){.settings = &settings, .printer = &printer_setup};
        if (websrv_open(&web, (uint16_t)web_port, (const char *)web_page, web_page_len, web_handler, &web_ctx)) {
            websrv_add_page(&web, "/printer-setup", (const char *)printer_setup_page, printer_setup_page_len);
            LOG_I("web page: http://localhost:%d/  PC agent: ws://localhost:%d/ws", web_port, web_port);
        } else {
            LOG_W("cannot open the web page on port %d", web_port);
        }
    } else if (pc_link_ws) {
        LOG_W("--pc-link ws needs the web server (--web-port); using the mock agent");
        pc_link_ws = false;
    }
    mock_agent_init(&mock_pc, hal_sim_clock(), (agent_mode_t)ctl.pc_mode);   /* Live; the controls window changes it */
    pclink_init(&pc_link, &(pclink_cfg_t){.io = pc_link_ws ? websrv_pclink(&web) : &mock_pc.io, .clock = hal_sim_clock(),
                                          .store = &store, .device_version = DASH_VERSION,
                                          .verify = pairing_verify, .verify_user = &pairing,
                                          .pair = pairing_redeem, .pair_user = &pairing, .settings = &settings});
    if (pc_link_ws) {
        LOG_I("PC link: real agent over the WebSocket");
    }
    telemetry_init(&pc_link.cur);
    static manual_clock_t manual;
    manual_clock_init(&manual, hal_sim_clock());
    static time_src_t time_src;
    time_src = (time_src_t){.store = &store, .settings = &settings, .manual = &manual};
    int time_job = sched_add(&sched, &(sched_spec_t){.name = "time", .run = time_provider, .user = &time_src,
                                                     .period_ms = 1'000}, sim_now());
    int sys_job = sched_add(&sched, &(sched_spec_t){.name = "sys", .run = pclink_run, .user = &pc_link, .period_ms = 250},
                            sim_now());
    static weather_fetch_t weather;
    weather_fetch_init(&weather, hal_sim_http_pooled(), hal_sim_clock(), &store, &PLACE_DEFAULT);
    weather.lock = hal_sim_lock_new();
    int weather_job = sched_add(&net, &(sched_spec_t){.name = "weather", .run_net = weather_fetch_run, .user = &weather,
                                                      .period_ms = WEATHER_FETCH_PERIOD_MS, .priority = SCHED_PRIO_NORMAL},
                                sim_now());
    static stocks_fetch_t stocks;
    static stocks_link_t stocks_link;
    stocks_fetch_init(&stocks, hal_sim_http_pooled(), hal_sim_clock(), &store);
    stocks.lock = hal_sim_lock_new();
    stocks_link = (stocks_link_t){.settings = &settings, .stocks = &stocks, .store = &store, .mock = -1};
    apply_stocks(&stocks_link, true);
    int stocks_job = sched_add(&net, &(sched_spec_t){.name = "stocks", .run_net = stocks_fetch_run, .user = &stocks,
                                                     .period_ms = STOCKS_RUN_PERIOD_MS, .priority = SCHED_PRIO_NORMAL}, sim_now());
    static flights_fetch_t flights;   /* the planes around the weather place, from adsb.lol and adsbdb; off with --flights-mock */
    flights_fetch_init(&flights, hal_sim_http_pooled(), hal_sim_clock(), &store);
    flights.lock = hal_sim_lock_new();
    /* Two jobs: the radar itself, and the routes and types that only decorate it, which never hold the radar up. */
    int flights_job = sched_add(&net, &(sched_spec_t){.name = "flights", .run_net = flights_positions_run, .user = &flights,
                                                      .period_ms = FLIGHTS_POSITION_PERIOD_MS, .priority = SCHED_PRIO_HIGH}, sim_now());
    int flights_details_job = sched_add(&net, &(sched_spec_t){.name = "flight-details", .run_net = flights_details_run,
                                                              .user = &flights, .period_ms = FLIGHTS_RUN_PERIOD_MS,
                                                              .priority = SCHED_PRIO_LOW}, sim_now());
    static flights_link_t flights_link;
    flights_link = (flights_link_t){.settings = &settings, .flights = &flights, .sched = &net, .positions_job = flights_job};
    apply_flights(&flights_link);
    static geo_link_t geo;
    static ipgeo_t ipgeo;
    geo = (geo_link_t){.settings = &settings, .place_forced = place_forced, .sched = &net,
                       .weather_job = weather_job, .weather = &weather, .lock = hal_sim_lock_new()};
    ipgeo_init(&ipgeo, hal_sim_http_pooled(), on_geo_place, &geo);
    geo.geo_job = sched_add(&net, &(sched_spec_t){.name = "ipgeo", .run_net = ipgeo_run, .user = &ipgeo,
                                                  .period_ms = IPGEO_FETCH_PERIOD_MS, .priority = SCHED_PRIO_NORMAL}, sim_now());
    if (time_job < 0 || sys_job < 0 || weather_job < 0 || stocks_job < 0 || flights_job < 0 || flights_details_job < 0 ||
        geo.geo_job < 0) {
        LOG_E("cannot add scheduler jobs");
        return 1;
    }
    /* The local scheduler is stepped by the main loop (hal_sim_runner never makes a task). The net manager's workers
     * start just before the main loop, once the HTTP client is up and the jobs are set. */
    if (sched_start(&sched, hal_sim_clock(), hal_sim_runner())) {
        LOG_I("scheduler: own task");
    }

    if (stocks_mock >= 0) {   /* a canned market state instead of the live feed */
        if (stocks_mock >= STOCKS_PRESET_COUNT) {
            fprintf(stderr, "--stocks-mock wants 0..%d\n", STOCKS_PRESET_COUNT - 1);
            return 1;
        }
        sched_enable(&net, stocks_job, false, sim_now());
        stocks_link.mock = stocks_mock;
        publish_mock_stocks(&stocks_link);
        LOG_I("mock stocks: %s", stocks_preset_name(stocks_mock));
    }
    if (flights_mock >= FLIGHTS_PRESET_COUNT || flights_mock < -1) {
        fprintf(stderr, "--flights-mock wants 0..%d\n", FLIGHTS_PRESET_COUNT - 1);
        return 1;
    }
    if (flights_mock >= 0) {
        sched_enable(&net, flights_job, false, sim_now());   /* canned planes instead of the live feed */
        sched_enable(&net, flights_details_job, false, sim_now());
        LOG_I("mock flights: %s", flights_preset_name(flights_mock));
    }
    if (printer_mock >= PRINTER_PRESET_COUNT || printer_mock < -1) {
        fprintf(stderr, "--printer-mock wants 0..%d\n", PRINTER_PRESET_COUNT - 1);
        return 1;
    }
    if (printer_mock >= 0) {
        LOG_I("mock printer: %s", printer_preset_name(printer_mock));
    }
    if (!hal_sim_http_init()) {
        LOG_E("cannot start the HTTP client");
        return 1;
    }
    hal_sim_http_set_offline(offline);
    ctl.offline = offline;
    if (!sim_place(ctl.place) || (ctl.mock && !weather_preset(ctl.preset))) {
        fprintf(stderr, "--weather-place wants 0..%d, --weather-mock 0..%d\n",
                sim_place_count() - 1, weather_preset_count() - 1);
        return 1;
    }
    apply_ctl(&ctl, &net, weather_job, &weather, &store, &geo);
    if (offline) {
        LOG_I("offline: every HTTP request fails");
    }

    lv_init();
    lv_tick_set_cb(tick_cb);

    lv_display_t *disp = lv_sdl_window_create(SIM_W, SIM_H);
    lv_sdl_window_set_title(disp, "Smart Dashboard Simulator");
#ifdef DASH_DEV_BUILD
    lv_display_add_event_cb(disp, dev_refr_start, LV_EVENT_REFR_START, nullptr);
    lv_display_add_event_cb(disp, dev_refr_ready, LV_EVENT_REFR_READY, nullptr);
#endif
    uint32_t next_drawn = 1000;
    if (log_drawn) {
        lv_display_add_event_cb(disp, page_invalidated, LV_EVENT_INVALIDATE_AREA, nullptr);
    }
    lv_sdl_mouse_create();
    SDL_AddEventWatch(event_watch, nullptr);
    lv_display_t *panel_disp = panel ? sim_panel_create(&ctl) : nullptr;
    if (panel && !panel_disp) {
        LOG_W("cannot open the controls window");
    }

    /* The picture of the plate on the Printer page: fetched from Bambu Cloud for the job the printer reports, or, with
     * --printer-pic, a PNG file shown as the picture (nothing is fetched then). */
    static uint8_t plate_buf_a[PLATE_PNG_MAX], plate_buf_b[PLATE_PNG_MAX];
    static plate_pic_t plate_pic;
    static plate_fetch_t plate_fetch;
    plate_pic_init(&plate_pic, plate_buf_a, plate_buf_b);
    if (printer_pic_path != nullptr) {
        FILE *pf = fopen(printer_pic_path, "rb");
        size_t pn = pf != nullptr ? fread(plate_buf_a, 1, PLATE_PNG_MAX, pf) : 0;
        if (pf != nullptr) {
            fclose(pf);
        }
        static uint8_t *const keep = plate_buf_a;
        if (pn == 0 || !plate_pic_put(&plate_pic, "sim", 1, keep, pn)) {
            fprintf(stderr, "--printer-pic: %s is not a PNG of at most %zu bytes\n", printer_pic_path, (size_t)PLATE_PNG_MAX);
            return 2;
        }
    } else {
        plate_fetch_init(&plate_fetch, hal_sim_http_pooled(), hal_sim_clock(), &kv.kv, &store, &plate_pic);
        int plate_job = sched_add(&net, &(sched_spec_t){.name = "plate", .run_net = plate_fetch_run, .user = &plate_fetch,
                                                        .period_ms = PLATE_RUN_PERIOD_MS, .priority = SCHED_PRIO_LOW}, sim_now());
        (void)plate_job;
    }
    printer_page_set_picture(&plate_pic);
    if (link_mock_n >= LINK_MOCK_COUNT || link_mock_n < -1) {
        fprintf(stderr, "--printer-link-mock wants 0..%d\n", LINK_MOCK_COUNT - 1);
        return 2;
    }
    if (link_mock_n >= 0) {
        link_mock(link_mock_n, &printer_setup, &store, sim_now());
    }

    /* The printer itself: the MQTT link to Bambu Cloud for the printer set up in Settings. A canned state from
     * --printer-mock takes its place. */
    static printer_link_t printer_link;
    if (printer_mock < 0 && link_mock_n < 0) {
        printer_link_init(&printer_link, &(printer_link_cfg_t){.http = hal_sim_http_pooled(), .tls = hal_sim_tls(),
                                                               .clock = hal_sim_clock(), .kv = &kv.kv, .store = &store});
        if (sched_add(&net, &(sched_spec_t){.name = "printer", .run_net = printer_link_run, .user = &printer_link,
                                            .period_ms = PRINTER_LINK_PERIOD_MS, .priority = SCHED_PRIO_NORMAL}, sim_now()) < 0) {
            LOG_E("no room in the scheduler for the printer link");
        }
    }

    shell_init(lv_screen_active(), &settings, &store);
    settings_subscribe(&settings, on_location_setting, &ctl);
    settings_subscribe(&settings, on_stocks_setting, &stocks_link);
    settings_subscribe(&settings, on_flights_setting, &flights_link);
    static city_search_t city;
    city_search_init(&city, hal_sim_http(), hal_sim_worker_runner());   /* a thread, so typing and drawing go on while it waits */
    settings_page_set_search(&city);
    settings_page_set_manual_clock(&manual);
    if (manual_start) {
        (void)manual_clock_set(&manual, manual_start);
    }
    static wifi_t wifi;
    wifi_init(&wifi, hal_sim_wifi(hal_sim_clock(), !wifi_off), &kv.kv);
    (void)wifi_restore(&wifi);
    settings_page_set_wifi(&wifi);
    shell_set_wifi(&wifi);
    static refresh_link_t refresh_link;
    refresh_link = (refresh_link_t){.net = &net, .store = &store, .ctl = &ctl, .stocks = &stocks_link,
                                    .jobs = {weather_job, stocks_job, flights_job, flights_details_job}};
    shell_on_refresh(on_refresh, &refresh_link);
    if (focus_how != nullptr && !start_focus(shell_focus(), focus_how)) {
        fprintf(stderr, "--focus wants run, paused or done\n");
        return 2;
    }
    settings_page_set_pairing(&pairing, &pc_link);
    char setup_url[96];
    snprintf(setup_url, sizeof setup_url, "http://localhost:%d/printer-setup", web_port);   /* the device shows its LAN address */
    settings_page_set_printer(&printer_setup, &store);
    printer_page_set_setup(&printer_setup, setup_url, &printer_link);
    static stock_search_t stock_find;
    stock_search_init(&stock_find, stocks_mock >= 0 && !offline ? stocks_preset_search(hal_sim_clock()) : hal_sim_http(), hal_sim_worker_runner());
    stocks_page_set_search(&stock_find);
    stocks_page_on_select(on_stock_selected, &stocks_link);
    shell_show_page(page);
    stocks_page_select(stock_select);
    if (flight_select != nullptr) {
        flights_page_select(flight_select);
    }
    if (stocks_edit) {
        stocks_page_edit(true);
    }
    if (stocks_add) {
        stocks_page_open_add(stocks_add_text);
    }
    if (show_popup) {
        shell_show_menu(true);
    }
    if (bedside) {
        shell_show_cover(COVER_BEDSIDE);
    }
    if (show_settings) {
        shell_show_settings(true);
        if (settings_cat >= 0) {
            settings_page_select(settings_cat);
        }
        if (settings_picker) {
            settings_page_open_hours(settings_picker);
        }
        if (settings_set_time) {
            settings_page_open_set_time();
        }
        if (settings_city) {
            settings_page_open_city(settings_city);
        }
        if (settings_wifi || wifi_other) {
            settings_page_open_wifi(settings_wifi);
        }
    }

    int shot_done = 0;
    uint32_t next_ui_tick = 0, next_wifi_poll = 0, next_mock = weather_max_age_ms / 2, next_flights_pub = 0;
    bool flights_cached_done = false;
    uint32_t next_printer_pub = 0;
    bool printer_cached_done = false;
    static printer_rec_t printer_pub;
    if (printer_mock >= 0) {
        (void)printer_preset_fill(printer_mock, &printer_pub);
    }
    bool fetch_flights = false;   /* planes were wanted then; the Home switch changes it without a page change */
    int fetch_page = -1;       /* the page the fetch jobs were last set up for */
    uint32_t page_since = 0;   /* when that page came on screen */
    bool page_settled = false; /* its jobs were resumed (leaving a page pauses at once, arriving waits PAGE_SETTLE_MS) */

    int net_workers = sched_start_workers(&net, hal_sim_clock(), hal_sim_worker_runner(), NET_WORKERS);
    if (net_workers > 0) {
        LOG_I("net manager: %d worker threads", net_workers);
    } else {
        LOG_W("net manager: no worker threads, stepped from the main loop (the screen will stall during requests)");
    }

    uint32_t last_loop_ms = 0;
    while (!g_quit) {
        uint32_t now = SDL_GetTicks();
        if (last_loop_ms != 0 && now - last_loop_ms > 250) {   /* nothing on this thread should ever wait on the network */
            LOG_W("main loop stalled for %u ms", (unsigned)(now - last_loop_ms));
        }
        last_loop_ms = now;

        if (flights_mock >= 0 && (g_flights_changed || (int32_t)(now - next_flights_pub) >= 0)) {
            g_flights_changed = false;   /* canned planes, kept fresh like a feed would */
            static flights_rec_t pub;
            (void)flights_preset_fill(flights_mock, flights_radius_nm((int)settings.v.fl_radius, (int)settings.v.fl_units), now, &pub);
            if (flights_mock != FLIGHTS_PRESET_OLD || !flights_cached_done) {   /* a stale preset is published once and left to age */
                (void)store_publish(&store, STORE_FLIGHTS, &pub, sizeof pub, flights_mock == FLIGHTS_PRESET_OLD ? SRC_CACHED : SRC_LIVE, sim_now());
                flights_cached_done = true;
            }
            next_flights_pub = now + flights_preset_period_ms(flights_mock);
        }

        if (printer_mock >= 0 && (int32_t)(now - next_printer_pub) >= 0) {
            if (printer_mock == 6) {
                printer_preset_advance(&printer_pub);   /* a small report every second, merged into the record */
            } else if (printer_mock == 25) {
                printer_preset_clear_one(&printer_pub);
            }
            if (printer_mock != 5 || !printer_cached_done) {   /* a stale preset is published once and left to age */
                (void)store_publish(&store, STORE_PRINTER, &printer_pub, sizeof printer_pub,
                                    printer_mock == 5 ? SRC_CACHED : SRC_LIVE, sim_now() - (printer_mock == 5 ? g_data_age_ms : 0));
                printer_cached_done = true;
            }
            next_printer_pub = now + (printer_mock == 6 || printer_mock == 25 ? 1000 : 10'000);
        }

        if (offline_after_ms && now >= offline_after_ms) {
            ctl.offline = true;
            offline_after_ms = 0;
            ctl.changed = true;
            sim_panel_sync();
        }
        if (ctl.changed) {
            ctl.changed = false;
            apply_ctl(&ctl, &net, weather_job, &weather, &store, &geo);
            next_mock = now + weather_max_age_ms / 2;
        } else if (ctl.mock && (int32_t)(now - next_mock) >= 0) {
            publish_mock(&store, ctl.preset);   /* keep the mock record fresh like a fetch would */
            next_mock = now + weather_max_age_ms / 2;
        }
        if (ctl.pc_changed) {   /* the mock PC agent: live, absent, ... */
            ctl.pc_changed = false;
            mock_agent_set_mode(&mock_pc, (agent_mode_t)ctl.pc_mode);
            LOG_I("mock PC agent: %s", mock_agent_mode_label((agent_mode_t)ctl.pc_mode));
        }
        place_t radar_home;
        weather_fetch_get_place(&weather, &radar_home);
        bool home_known = settings.have_place || !geo_active(&geo, &ctl);   /* no planes of the default place while home is looked up */
        if (home_known && flights_fetch_set_place(&flights, radar_home.latitude, radar_home.longitude)) {   /* the radar follows the weather place */
            (void)sched_trigger(&net, flights_job, sim_now());
        }
        geo_poll(&geo);
        int shown = shell_page();
        /* Fetch only for the page on screen; Home shows weather, stocks and the closest plane. Leaving a page pauses its jobs at once (a
         * request in flight is dropped); arriving resumes them only after the page has stayed for PAGE_SETTLE_MS, so
         * swiping through pages starts no request nobody looks at. The first page of the run starts at once. */
        bool want_weather = shown == PAGE_HOME || shown == PAGE_WEATHER;
        bool want_stocks = shown == PAGE_HOME || shown == PAGE_STOCKS;
        bool want_flights = shown == PAGE_FLIGHTS || (shown == PAGE_HOME && settings.v.home_plane_on != 0);
        bool first_page = fetch_page < 0;
        uint32_t fetch_now = sim_now();   /* the clock shell_tick() gets: the warning dot follows what is fetched */
        if (shown != fetch_page || want_flights != fetch_flights) {
            fetch_page = shown;
            fetch_flights = want_flights;
            page_since = now;
            page_settled = false;
            if (!want_weather) {
                sched_pause(&net, weather_job, true);
                pages_set_fetching(PAGES_FEED_WEATHER, false, fetch_now);
            }
            if (!want_stocks) {
                sched_pause(&net, stocks_job, true);
                pages_set_fetching(PAGES_FEED_STOCKS, false, fetch_now);
            }
            if (!want_flights) {
                sched_pause(&net, flights_job, true);
                sched_pause(&net, flights_details_job, true);
                pages_set_fetching(PAGES_FEED_FLIGHTS, false, fetch_now);
            }
        }
        if (!page_settled && (first_page || now - page_since >= PAGE_SETTLE_MS)) {
            page_settled = true;
            sched_pause(&net, weather_job, !want_weather);
            sched_pause(&net, stocks_job, !want_stocks);
            sched_pause(&net, flights_job, !want_flights);
            sched_pause(&net, flights_details_job, !want_flights);
            pages_set_fetching(PAGES_FEED_WEATHER, want_weather, fetch_now);
            pages_set_fetching(PAGES_FEED_STOCKS, want_stocks, fetch_now);
            pages_set_fetching(PAGES_FEED_FLIGHTS, want_flights, fetch_now);
            /* The page's own data goes before the cards of Home. */
            (void)sched_set_priority(&net, weather_job, shown == PAGE_WEATHER ? SCHED_PRIO_HIGH : SCHED_PRIO_NORMAL);
            (void)sched_set_priority(&net, stocks_job, shown == PAGE_STOCKS ? SCHED_PRIO_HIGH : SCHED_PRIO_NORMAL);
        }
        sched_step(&sched, sim_now());
        if (net_workers == 0) {
            sched_step(&net, sim_now());
        }
        if ((int32_t)(now - next_ui_tick) >= 0) {   /* the UI polls the store about 4 times a second */
            shell_tick(sim_now());
            next_ui_tick = now + 250;
        }
        settings_tick(&settings, now);
        websrv_poll(&web, now);
#ifdef DASH_DEV_BUILD
        devstats_tick(&g_dev, sim_now());
#endif
        if (log_drawn && (int32_t)(now - next_drawn) >= 0) {
            log_drawn_pixels();
            next_drawn = now + 1000;
        }
        if ((int32_t)(now - next_wifi_poll) >= 0) {
            wifi_poll(&wifi);
            next_wifi_poll = now + 100;
        }
        tap_step(taps, tap_count, now);
        if (swipe_test) {
            swipe_test_step(&swipe, now);
            if (swipe.result >= 0) {
                g_quit = 1;
            }
        }

        uint32_t wait = lv_timer_handler();
        shell_frame();
        SDL_Delay(wait > 16 ? 16 : (wait < 2 ? 2 : wait));

        if (shot_path && !shot_done && now >= shot_after_ms) {
            lv_refr_now(nullptr);
            lv_obj_t *overlay = lv_obj_get_child(lv_layer_top(), 0);
            save_screenshot(lv_screen_active(), shot_path, overlay != nullptr ? lv_obj_get_style_bg_opa(overlay, 0) : 0);
            if (panel_disp) {   /* the controls window goes next to it as <file>.panel.bmp */
                char panel_path[600];
                snprintf(panel_path, sizeof panel_path, "%s.panel.bmp", shot_path);
                lv_refr_now(panel_disp);
                save_screenshot(lv_display_get_screen_active(panel_disp), panel_path, 0);
            }
            shot_done = 1;
            if (!exit_after_ms) {
                g_quit = 1;
            }
        }
        if (exit_after_ms && now >= exit_after_ms) {
            g_quit = 1;
        }
    }

    sched_stop(&net);   /* workers finish the request in hand and leave; a request is bounded by its timeout */
    for (uint32_t waited = 0; atomic_load(&net.active) > 0 && waited < 3000; waited += 10) {
        SDL_Delay(10);
    }
    if (atomic_load(&net.active) > 0) {
        LOG_W("net manager: %d worker(s) still in a request at exit", atomic_load(&net.active));
    }
    settings_flush(&settings);
    websrv_close(&web);
    LOG_I("exit");
    SDL_DelEventWatch(event_watch, nullptr);
    /* lv_display_delete() deletes the sys/top/bottom layers, which are not in the display's screen list, so
     * LVGL itself warns "No screen found" for each. Nothing here is wrong; silence its log for the teardown. */
    lv_log_register_print_cb(discard_lvgl_log);
    close_lvgl();
    hal_sim_http_deinit();
    logger_clear_sinks();
    hal_sim_log_file_close(&log_file);
    return swipe.result > 0 ? 1 : 0;
}
