/* The dashboard on the board, stage 1: the real pages with sample data, touch and swiping; no network and nothing saved.
 * This file puts the parts together, as simulator/main.c does; only platform/ includes ESP-IDF headers. */
#define LOG_TAG "app"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "base/logger.h"
#include "base/store.h"
#include "bench.h"
#include "flights/flights.h"
#include "board.h"
#include "hal_sim.h"
#include "manual_clock.h"
#include "pages.h"
#include "place/city_search.h"
#include "printer/plate_pic.h"
#include "printer/printer_link.h"
#include "printer/printer_setup.h"
#include "printer_page.h"
#include "sample_data.h"
#include "settings.h"
#include "settings_page.h"
#include "shell.h"
#include "stocks/stock_search.h"
#include "stocks/stocks_fetch.h"
#include "stocks_page.h"
#include "stocks_presets.h"
#include "system/pairing.h"
#include "system/pclink.h"
#include "system/telemetry.h"
#include "records.h"
#include "weather/weather_fetch.h"
#include "printer/printer.h"
#include "version.h"
#include "wifi.h"
#include "wifi_sim.h"

#define UI_TICK_MS   250
#define WIFI_POLL_MS 100

static settings_t      settings;
static store_t         store;
static wifi_t          wifi;
static manual_clock_t  manual;
static uint32_t        next_tick, next_wifi;

/* The time the program was built, taken as if it were UTC: there is no network to get the real time from yet. */
static int64_t build_time(void)
{
    static const char MONTHS[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
    char      month[4] = {};
    struct tm t = {};
    if (sscanf(__DATE__, "%3s %d %d", month, &t.tm_mday, &t.tm_year) != 3 ||
        sscanf(__TIME__, "%d:%d:%d", &t.tm_hour, &t.tm_min, &t.tm_sec) != 3) {
        return 0;
    }
    t.tm_mon = (int)((strstr(MONTHS, month) - MONTHS) / 3);
    t.tm_year -= 1900;
    return (int64_t)mktime(&t);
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
    static uint8_t            device_body[1];
    return store_bind(&store, STORE_TIME, &time_body, sizeof time_body, 3'000) &&
           store_bind(&store, STORE_SYS, &sys_body, sizeof sys_body, TELEMETRY_STALE_AFTER_MS) &&
           store_bind(&store, STORE_WEATHER, &weather_body, sizeof weather_body, WEATHER_MAX_AGE_MS) &&
           store_bind(&store, STORE_STOCKS, &stocks_body, sizeof stocks_body, STOCKS_MAX_AGE_MS) &&
           store_bind(&store, STORE_FLIGHTS, &flights_body, sizeof flights_body, FLIGHTS_MAX_AGE_MS) &&
           store_bind(&store, STORE_PRINTER, &printer_body, sizeof printer_body, PRINTER_MAX_AGE_MS) &&
           store_bind(&store, STORE_PRINTER_LINK, &printer_link_body, sizeof printer_link_body, 86'400'000) &&
           store_bind(&store, STORE_DEVICE, device_body, sizeof device_body, 60'000);
}

static void on_refresh(void *user)
{
    (void)user;
    sample_data_refresh();
}

static void on_stock_selected(const char *symbol, void *user)
{
    (void)user;
    sample_data_choose_stock(symbol);
}

static void start(void)
{
    logger_set_lock(board_lock_new());
    logger_set_clock(lv_tick_get);
    logger_set_level(HAL_LOG_INFO);
    logger_add_sink(board_log_sink());
    LOG_I("dashboard %s, sample data", DASH_VERSION);

    board_clock_set(build_time());

    static hal_sim_kv_t kv;   /* in memory: stage 2 keeps the settings in NVS */
    hal_sim_kv_open(&kv, nullptr);
    settings_init(&settings, &kv.kv);
    static pairing_t pairing;
    pairing_init(&pairing, &(pairing_cfg_t){.kv = &kv.kv, .clock = board_clock(), .random = board_random()});
    static printer_setup_t printer_setup;
    printer_setup_init(&printer_setup, &(printer_setup_cfg_t){.kv = &kv.kv, .clock = board_clock(), .random = board_random()});
    store_init(&store, board_lock_new());
    if (!bind_records()) {
        LOG_E("cannot bind the store records");
    }
    sample_data_start(&store, &settings, board_clock());

    static plate_pic_t plate;   /* no picture of the print */
    printer_page_set_picture(&plate);

    shell_init(lv_screen_active(), &settings, &store);
    shell_set_backlight(board_backlight());
    shell_set_slide(board_slide(), &store);

    static city_search_t city;
    city_search_init(&city, board_http_offline(), board_runner());
    settings_page_set_search(&city);
    manual_clock_init(&manual, board_clock());
    settings_page_set_manual_clock(&manual);
    wifi_init(&wifi, hal_sim_wifi(board_clock(), true), &kv.kv);   /* a made-up radio until stage 3 */
    settings_page_set_wifi(&wifi);
    shell_set_wifi(&wifi);
    shell_on_refresh(on_refresh, nullptr);
    settings_page_set_pairing(&pairing, sample_data_pc_link());
    static printer_link_t printer_link;   /* never run */
    settings_page_set_printer(&printer_setup, &store);
    printer_page_set_setup(&printer_setup, "http://dashboard.local/printer-setup", &printer_link);
    static stock_search_t stock_find;
    stock_search_init(&stock_find, stocks_preset_search(board_clock()), board_runner());
    stocks_page_set_search(&stock_find);
    stocks_page_on_select(on_stock_selected, nullptr);

    shell_show_page(PAGE_HOME);
    stocks_page_select(0);
#ifdef DASH_BENCH
    logger_set_level(HAL_LOG_DEBUG);
    bench_start();
#endif
}

static void step(uint32_t now)
{
    shell_frame();
    sample_data_step(now);
    if ((int32_t)(now - next_tick) >= 0) {
        next_tick = now + UI_TICK_MS;
        shell_tick(board_clock()->now_ms(board_clock()->ctx));
    }
    if ((int32_t)(now - next_wifi) >= 0) {
        next_wifi = now + WIFI_POLL_MS;
        wifi_poll(&wifi);
    }
    settings_tick(&settings, now);
}

void app_main(void)
{
    board_run(start, step);
}
