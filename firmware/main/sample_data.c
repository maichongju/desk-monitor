#define LOG_TAG "sample"

#include "sample_data.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "base/logger.h"
#include "flights/flights.h"
#include "flights_presets.h"
#include "mock_agent.h"
#include "printer_presets.h"
#include "records.h"
#include "stocks_presets.h"
#include "system/pclink.h"
#include "version.h"
#include "weather_presets.h"

enum { STOCKS_PRESET = 0, FLIGHTS_PRESET = 0, PRINTER_PRESET = 0 };

/* Often enough that nothing turns old. */
constexpr uint32_t PC_STEP_MS = 250;
constexpr uint32_t CLOCK_MS = 1000;
constexpr uint32_t WEATHER_MS = 600'000;
constexpr uint32_t STOCKS_MS = 30'000;
constexpr uint32_t PRINTER_MS = 10'000;

static struct {
    int                weather;   /* preset */
    store_t           *store;
    settings_t        *settings;
    const hal_clock_t *clock;
    mock_agent_t       agent;
    pclink_t           link;
    char               chosen[STOCK_SYMBOL_MAX];
    uint32_t           next_pc, next_clock, next_weather, next_stocks, next_flights, next_printer;
} sd;

static uint32_t now_ms(void)
{
    return sd.clock->now_ms(sd.clock->ctx);
}

static void publish_time(void)
{
    time_t     t = (time_t)sd.clock->unix_s(sd.clock->ctx);
    struct tm *lt = localtime(&t);
    time_rec_t rec = {.hour = (int8_t)lt->tm_hour, .minute = (int8_t)lt->tm_min, .weekday = (int8_t)lt->tm_wday,
                      .month = (int8_t)(lt->tm_mon + 1), .day = (int8_t)lt->tm_mday};
    (void)store_publish(sd.store, STORE_TIME, &rec, sizeof rec, SRC_LIVE, now_ms());
}

static void publish_weather(void)
{
    static weather_rec_t rec;
    weather_preset(sd.weather)->fill(&rec);
    (void)store_publish(sd.store, STORE_WEATHER, &rec, sizeof rec, SRC_LIVE, now_ms());
}

static void publish_stocks(void)
{
    static stocks_rec_t rec;
    const char *symbols[STOCKS_MAX];
    int n = settings_watch_count(sd.settings);
    for (int i = 0; i < n; i++) {
        symbols[i] = settings_watch_symbol(sd.settings, i);
    }
    if (stocks_preset_fill(STOCKS_PRESET, symbols, n, sd.chosen, &rec)) {
        (void)store_publish(sd.store, STORE_STOCKS, &rec, sizeof rec, SRC_LIVE, now_ms());
    }
}

static void publish_flights(void)
{
    static flights_rec_t rec;
    int radius = flights_radius_nm((int)sd.settings->v.fl_radius, (int)sd.settings->v.fl_units);
    (void)flights_preset_fill(FLIGHTS_PRESET, radius, now_ms(), &rec);
    (void)store_publish(sd.store, STORE_FLIGHTS, &rec, sizeof rec, SRC_LIVE, now_ms());
}

static void publish_printer(void)
{
    static printer_rec_t rec;
    if (printer_preset_fill(PRINTER_PRESET, &rec)) {
        (void)store_publish(sd.store, STORE_PRINTER, &rec, sizeof rec, SRC_LIVE, now_ms());
    }
}

static void on_setting(const char *key, void *user)
{
    (void)user;
    if (!strcmp(key, "st.list")) {
        publish_stocks();
    } else if (!strcmp(key, "fl.radius") || !strcmp(key, "fl.units")) {
        publish_flights();
    }
}

void sample_data_refresh(void)
{
    sd.next_pc = sd.next_clock = sd.next_weather = sd.next_stocks = sd.next_flights = sd.next_printer = now_ms();
}

void sample_data_weather(int preset)
{
    sd.weather = preset;
    publish_weather();
}

void sample_data_choose_stock(const char *symbol)
{
    snprintf(sd.chosen, sizeof sd.chosen, "%s", symbol);
    publish_stocks();
}

const void *sample_data_pc_link(void)
{
    return &sd.link;
}

void sample_data_start(store_t *store, settings_t *settings, const hal_clock_t *clock)
{
    sd.store = store;
    sd.settings = settings;
    sd.clock = clock;
    mock_agent_init(&sd.agent, clock, AGENT_LIVE);
    pclink_init(&sd.link, &(pclink_cfg_t){.io = &sd.agent.io, .clock = clock, .store = store, .device_version = DASH_VERSION,
                                          .settings = settings});
    telemetry_init(&sd.link.cur);
    settings_subscribe(settings, on_setting, nullptr);
    sample_data_refresh();
    sample_data_step(now_ms());
}

void sample_data_step(uint32_t now)
{
    (void)now;
    uint32_t t = now_ms();
    struct {
        uint32_t *next;
        uint32_t  period;
        void    (*publish)(void);
    } due[] = {
        {&sd.next_clock, CLOCK_MS, publish_time},
        {&sd.next_weather, WEATHER_MS, publish_weather},
        {&sd.next_stocks, STOCKS_MS, publish_stocks},
        {&sd.next_flights, flights_preset_period_ms(FLIGHTS_PRESET), publish_flights},
        {&sd.next_printer, PRINTER_MS, publish_printer},
    };
    for (size_t i = 0; i < sizeof due / sizeof due[0]; i++) {
        if ((int32_t)(t - *due[i].next) >= 0) {
            *due[i].next = t + due[i].period;
            due[i].publish();
        }
    }
    if ((int32_t)(t - sd.next_pc) >= 0) {
        sd.next_pc = t + PC_STEP_MS;
        (void)pclink_run(&sd.link);
    }
}
