/* The dashboard on the board: the real pages with touch and swiping, saved settings, sleep, a clock that survives a
 * restart, Wi-Fi, network time, live weather, stocks and flights, the web page, the PC link and the printer.
 * This file puts the parts together, as simulator/main.c does; only platform/ includes ESP-IDF headers.
 *
 * The measuring build can instead show made-up data over a made-up radio (CONFIG_DASH_SAMPLE). */
#define LOG_TAG "app"

#include <stdio.h>
#include <string.h>

#include "sdkconfig.h"

#include "base/logger.h"
#include "logsave.h"
#include "base/store.h"
#include "bench.h"
#include "flights/flights.h"
#include "board.h"
#include "manual_clock.h"
#include "pages.h"
#include "place/city_search.h"
#include "printer/plate_pic.h"
#include "printer/printer_link.h"
#include "printer/printer_setup.h"
#include "printer_page.h"
#include "reload_icon.h"
#include "settings.h"
#include "settings_page.h"
#include "shell.h"
#include "stocks/stock_search.h"
#include "stocks/stocks_fetch.h"
#include "stocks_page.h"
#include "time_keeper.h"
#include "usage_page.h"
#include "system/pairing.h"
#include "system/pclink.h"
#include "system/telemetry.h"
#include "records.h"
#include "weather/weather_fetch.h"
#include "printer/printer.h"
#include "version.h"
#include "wifi.h"
#ifdef CONFIG_DASH_SAMPLE
#include "sample_data.h"
#include "stocks_presets.h"
#include "wifi_sim.h"
#else
#include "base/scheduler.h"
#include "esp_heap_caps.h"
#include "feeds.h"
#include "place/tz.h"
#include "web_service.h"
#endif

#define UI_TICK_MS   250
#define WIFI_POLL_MS 100
#define NET_WORKERS  2     /* requests at once; each may hold one secure connection */

static settings_t      settings;
static store_t         store;
static wifi_t          wifi;
static manual_clock_t  manual;
static uint32_t        next_tick, next_wifi;
static printer_setup_t printer_setup;
static printer_link_t  printer_link;
static plate_pic_t     plate;   /* the picture of the print */

#ifndef CONFIG_DASH_SAMPLE
static logsave_t *saver;   /* the log on the memory card */

/* The log settings: whether it is saved, how much of it, and how much goes into it. */
static void apply_log(void)
{
    int32_t save = 1, mb = 5, all = 0, detail = 0;
    (void)settings_get(&settings, "log.save", &save);
    (void)settings_get(&settings, "log.size", &mb);
    (void)settings_get(&settings, "log.all", &all);
    (void)settings_get(&settings, "log.detail", &detail);
#ifdef DASH_BENCH
    logger_set_level(HAL_LOG_DEBUG);   /* the serial port shows it in any case */
#else
    logger_set_level(detail != 0 ? HAL_LOG_DEBUG : HAL_LOG_INFO);
#endif
    if (saver != nullptr) {
        logsave_set_options(saver, &(logsave_options_t){.on = save != 0, .keep_all = all != 0, .detail = detail != 0,
                                                        .limit = (uint64_t)mb * 1024 * 1024});
    }
}

static void on_log_setting(const char *key, void *user)
{
    (void)user;
    if (strncmp(key, "log.", 4) == 0) {
        apply_log();
    }
}

/* The log's lines carry the time on the wall, where the device is; its files are named by that date. */
static void log_time(uint32_t now)
{
    static uint32_t next;
    if (saver == nullptr || (int32_t)(now - next) < 0) {
        return;
    }
    next = now + 1000;
    int64_t local = 0;
    if (settings.v.clock_manual != 0) {
        local = manual_clock_local_ms(&manual) / 1000;
    } else {
        int64_t     utc = board_clock()->unix_s(board_clock()->ctx);
        const char *rule = tz_rule(settings_zone(&settings));
        int32_t     offset = 0;
        if (utc > 0 && rule != nullptr && tz_offset(rule, utc, &offset)) {
            local = utc + offset;
        }
    }
    logsave_set_time(saver, local, board_clock()->now_ms(board_clock()->ctx));
}

/* Connections that came or went since the last look. No name or address. */
static void log_links(hal_wifi_state_t wifi_state, bool agent)
{
    static const char *const NAMES[] = {"lost", "joining", "connected", "refused the sign-in", "not found"};
    static hal_wifi_state_t  wifi_was;
    static bool              agent_was;
    if (wifi_state != wifi_was && (unsigned)wifi_state < sizeof NAMES / sizeof NAMES[0]) {
        wifi_was = wifi_state;
        LOG_I("network %s", NAMES[wifi_state]);
    }
    if (agent != agent_was) {
        agent_was = agent;
        LOG_I("PC agent %s", agent ? "connected" : "gone");
    }
}
#endif

/* Where others find this device, on the printer setup screen (and its QR code) and the pairing screen: its address on
 * the network, or its name while it has none. */
static void show_address(const char *ip)
{
    const char *host = ip[0] != '\0' ? ip : BOARD_HOST_NAME ".local";
    char url[96];
    snprintf(url, sizeof url, "http://%s/printer-setup", host);
    printer_page_set_setup(&printer_setup, url, &printer_link);
    settings_page_set_agent_host(host);
}

/* One slot for each kind of data the pages show (base/store.h). */
static bool bind_records(void)
{
    static time_rec_t         time_body;
    static telemetry_t        sys_body;
    static weather_rec_t      weather_body;
    static stocks_rec_t       stocks_body;
    static flights_rec_t      flights_body;
    static printer_rec_t      printer_body;
    static printer_link_rec_t printer_link_body;
    static usage_rec_t        usage_body;
    static uint8_t            device_body[1];
    return store_bind(&store, STORE_TIME, &time_body, sizeof time_body, 3'000) &&
           store_bind(&store, STORE_SYS, &sys_body, sizeof sys_body, TELEMETRY_STALE_AFTER_MS) &&
           store_bind(&store, STORE_WEATHER, &weather_body, sizeof weather_body, WEATHER_MAX_AGE_MS) &&
           store_bind(&store, STORE_STOCKS, &stocks_body, sizeof stocks_body, STOCKS_MAX_AGE_MS) &&
           store_bind(&store, STORE_FLIGHTS, &flights_body, sizeof flights_body, FLIGHTS_MAX_AGE_MS) &&
           store_bind(&store, STORE_PRINTER, &printer_body, sizeof printer_body, PRINTER_MAX_AGE_MS) &&
           store_bind(&store, STORE_USAGE, &usage_body, sizeof usage_body, (uint32_t)USAGE_OLD_AFTER_S * 1000) &&
           store_bind(&store, STORE_PRINTER_LINK, &printer_link_body, sizeof printer_link_body, 86'400'000) &&
           store_bind(&store, STORE_DEVICE, device_body, sizeof device_body, 60'000);
}

#ifdef CONFIG_DASH_SAMPLE
static bool refresh_ask(pages_feed_t feed, void *user)
{
    (void)feed;
    (void)user;
    sample_data_refresh();
    return true;
}

static bool refresh_busy(pages_feed_t feed, void *user)
{
    (void)feed;
    (void)user;
    return false;   /* made up on the spot */
}

static void on_stock_selected(const char *symbol, void *user)
{
    (void)user;
    sample_data_choose_stock(symbol);
}
#else
static sched_t  net;       /* the net manager: every job that waits on the network */
static feeds_t  feeds;
static pclink_t pc_link;   /* the agent, over the web server's WebSocket */
static bool     online, time_asked;

static bool refresh_ask(pages_feed_t feed, void *user)
{
    (void)user;
    return feeds_refresh_page(&feeds, feed);
}

static bool refresh_busy(pages_feed_t feed, void *user)
{
    (void)user;
    return feeds_page_refreshing(&feeds, feed);
}

static void on_usage_refresh(unsigned services, void *user)
{
    (void)user;
    pclink_request_usage(&pc_link, services);
}

static void on_stock_selected(const char *symbol, void *user)
{
    (void)user;
    feeds_stock_selected(&feeds, symbol);
}

/* The web pages (the .html files of web/, gzipped and compiled in by CMake). */
extern const unsigned char web_page[];
extern const unsigned long web_page_len;
extern const unsigned char printer_setup_page[];
extern const unsigned long printer_setup_page_len;

/* One API request, on the UI task like a touch (board_web_poll). */
static int web_api(void *ctx, const char *method, const char *path, const char *body, size_t body_len, char *out, size_t cap)
{
    return web_service_api(ctx, method, path, body, body_len, board_clock()->now_ms(board_clock()->ctx), out, cap);
}

static void start_web(printer_setup_t *printer)
{
    static web_service_t service;
    service = (web_service_t){&settings, printer};
    if (!board_web_start(&(board_web_cfg_t){.watch_page = web_page, .watch_page_len = web_page_len,
                                            .printer_page = printer_setup_page, .printer_page_len = printer_setup_page_len,
                                            .api = web_api, .ctx = &service})) {
        LOG_E("no web page and no PC link");
    }
}

/* The printer link and the plate picture are jobs of the net manager, as in the simulator. */
static void add_printer_jobs(hal_kv_t *kv)
{
    static plate_fetch_t plate_fetch;
    uint8_t *a = heap_caps_malloc(PLATE_PNG_MAX, MALLOC_CAP_SPIRAM), *b = heap_caps_malloc(PLATE_PNG_MAX, MALLOC_CAP_SPIRAM);
    printer_link_init(&printer_link, &(printer_link_cfg_t){.http = board_http(), .tls = board_tls(), .clock = board_clock(),
                                                           .kv = kv, .store = &store});
    uint32_t now = board_clock()->now_ms(board_clock()->ctx);
    if (sched_add(&net, &(sched_spec_t){.name = "printer", .run_net = printer_link_run, .user = &printer_link,
                                        .period_ms = PRINTER_LINK_PERIOD_MS, .priority = SCHED_PRIO_NORMAL}, now) < 0) {
        LOG_E("no room in the scheduler for the printer link");
    }
    if (a == nullptr || b == nullptr) {
        LOG_E("no memory for the picture of the print");
        return;
    }
    plate_pic_init(&plate, a, b);
    plate_fetch_init(&plate_fetch, board_http(), board_clock(), kv, &store, &plate);
    if (sched_add(&net, &(sched_spec_t){.name = "plate", .run_net = plate_fetch_run, .user = &plate_fetch,
                                        .period_ms = PLATE_RUN_PERIOD_MS, .priority = SCHED_PRIO_LOW}, now) < 0) {
        LOG_E("no room in the scheduler for the picture of the print");
    }
}

static void start_feeds(void)
{
    sched_init(&net, board_lock_new());
    net.idle_wait_ms = 100;   /* a triggered job starts within 100 ms */
    if (!feeds_init(&feeds, &(feeds_cfg_t){.net = &net, .settings = &settings, .store = &store, .clock = board_clock(),
                                           .http = board_http(),
                                           .lock_new = board_lock_new})) {
        LOG_E("cannot add the fetch jobs");
        return;
    }
    (void)feeds_location(&feeds);
    add_printer_jobs(board_kv());
    if (sched_start_workers(&net, board_clock(), board_runner(), NET_WORKERS) == 0) {
        LOG_E("cannot start the workers: nothing will be fetched");
    }
}

/* The network came or went. Requests need the time too, for the certificates' dates: after a power cut the fetching
 * starts when the network's time is in. */
static void follow_network(void)
{
    hal_wifi_status_t st;
    board_wifi()->status(board_wifi()->ctx, &st);
    bool connected = st.state == HAL_WIFI_CONNECTED;
    log_links(st.state, pc_link.linked);
    static char shown[HAL_WIFI_IP_MAX];
    const char *ip = connected ? st.ip : "";
    if (strcmp(shown, ip) != 0) {
        snprintf(shown, sizeof shown, "%s", ip);
        show_address(shown);
    }
    if (connected && !time_asked) {   /* from here on it repeats by itself */
        time_asked = true;
        board_sntp_start();
    }
    bool now_online = connected && board_clock()->unix_s(board_clock()->ctx) > 0;
    if (now_online && !online) {
        feeds_reconnected(&feeds);
        printer_link_retry(&printer_link);
    }
    online = now_online;
}
#endif

static void flush_settings(void)
{
    if (!settings_flush(&settings)) {
        LOG_E("the last changes could not be saved");
    }
}

static void start(void)
{
    logger_set_lock(board_lock_new());
    logger_set_clock(lv_tick_get);
    logger_set_level(HAL_LOG_INFO);
    logger_add_sink(board_log_sink());
#ifdef CONFIG_DASH_SAMPLE
    LOG_I("dashboard %s, sample data", DASH_VERSION);
#else
    saver = board_log_start();
    if (saver != nullptr) {
        hal_log_sink_t sink = logsave_sink(saver);
        logger_add_sink(&sink);
    }
    LOG_I("dashboard %s, last reset: %s", DASH_VERSION, board_reset_reason());
#endif

    hal_kv_t *kv = board_kv();
    settings_init(&settings, kv);
    board_on_restart(flush_settings);   /* a change of the last two seconds is saved too */
#ifndef CONFIG_DASH_SAMPLE
    apply_log();
    (void)settings_subscribe(&settings, on_log_setting, nullptr);
#endif
    static pairing_t pairing;
    pairing_init(&pairing, &(pairing_cfg_t){.kv = kv, .clock = board_clock(), .random = board_random()});
    printer_creds_set_lock(board_lock_new());   /* the printer link reads the sign-in from a worker */
    printer_setup_init(&printer_setup, &(printer_setup_cfg_t){.kv = kv, .clock = board_clock(), .random = board_random()});
    store_init(&store, board_lock_new());
    if (!bind_records()) {
        LOG_E("cannot bind the store records");
    }
#ifdef CONFIG_DASH_SAMPLE
    sample_data_start(&store, &settings, board_clock());
#endif

    printer_page_set_picture(&plate);

    shell_init(lv_screen_active(), &settings, &store);
    shell_set_backlight(board_backlight());
    shell_set_slide(board_slide(), &store);

    static city_search_t city;
#ifdef CONFIG_DASH_SAMPLE
    city_search_init(&city, board_http_offline(), board_runner());
#else
    city_search_init(&city, board_http(), board_runner());
#endif
    settings_page_set_search(&city);
    manual_clock_init(&manual, board_clock());
    time_keeper_start(&manual, &settings, &store);
    time_keeper_step(board_clock()->now_ms(board_clock()->ctx));
    settings_page_set_manual_clock(&manual);
#ifdef CONFIG_DASH_SAMPLE
    wifi_init(&wifi, hal_sim_wifi(board_clock(), true), kv);
#else
    wifi_init(&wifi, board_wifi(), kv);
#endif
    (void)wifi_restore(&wifi);   /* does not wait: the radio starts and joins on its own task */
    settings_page_set_wifi(&wifi);
    shell_set_wifi(&wifi);
    reload_icon_host(&(reload_host_t){.ask = refresh_ask, .busy = refresh_busy});
#ifndef CONFIG_DASH_SAMPLE
    usage_page_on_refresh(on_usage_refresh, nullptr);
#endif
#ifdef CONFIG_DASH_SAMPLE
    settings_page_set_pairing(&pairing, sample_data_pc_link());
#else
    pclink_init(&pc_link, &(pclink_cfg_t){.io = board_web_pclink(), .clock = board_clock(), .store = &store,
                                          .device_version = DASH_VERSION,
                                          .verify = pairing_verify, .verify_user = &pairing,
                                          .pair = pairing_redeem, .pair_user = &pairing, .settings = &settings});
    telemetry_init(&pc_link.cur);
    settings_page_set_pairing(&pairing, &pc_link);
#endif
    settings_page_set_printer(&printer_setup, &store);
#ifndef CONFIG_DASH_SAMPLE
    settings_page_set_log(saver);
#endif
    show_address("");
    static stock_search_t stock_find;
#ifdef CONFIG_DASH_SAMPLE
    stock_search_init(&stock_find, stocks_preset_search(board_clock()), board_runner());
#else
    stock_search_init(&stock_find, board_http(), board_runner());
#endif
    stocks_page_set_search(&stock_find);
    stocks_page_on_select(on_stock_selected, nullptr);

    shell_show_page(PAGE_HOME);
#ifndef CONFIG_DASH_SAMPLE
    start_web(&printer_setup);
    start_feeds();
#endif
    stocks_page_select(0);
#ifdef DASH_BENCH
    logger_set_level(HAL_LOG_DEBUG);
    bench_start(&(bench_ctx_t){.settings = &settings, .kv = kv, .wifi = &wifi, .pairing = &pairing, .printer = &printer_setup,
                               .manual = &manual, .store = &store,
#ifndef CONFIG_DASH_SAMPLE
                               .net = &net, .feeds = &feeds,
#endif
    });
#endif
}

static void step(uint32_t now)
{
    shell_frame();
#ifdef CONFIG_DASH_SAMPLE
    sample_data_step(now);
#else
    feeds_poll(&feeds);
    board_web_poll();
    log_time(now);
#endif
    time_keeper_step(now);
    if ((int32_t)(now - next_tick) >= 0) {
        next_tick = now + UI_TICK_MS;
        shell_tick(board_clock()->now_ms(board_clock()->ctx));
    }
    if ((int32_t)(now - next_wifi) >= 0) {
        next_wifi = now + WIFI_POLL_MS;
        wifi_poll(&wifi);
#ifndef CONFIG_DASH_SAMPLE
        follow_network();
        (void)pclink_run(&pc_link);
#endif
    }
    settings_tick(&settings, now);
}

void app_main(void)
{
    board_run(start, step);
}
