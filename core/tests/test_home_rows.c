#include <assert.h>
#include <stdio.h>

#include "home_rows.h"

static settings_t    settings;
static focus_t       focus;
static time_rec_t    now;
static weather_rec_t weather;
static sys_rec_t     sys;
static stocks_rec_t  stocks;
static printer_rec_t printer;
static flights_rec_t flights;
static home_input_t  in;

/* A normal evening: PC on and cool, five stocks, a print half way, a plane in range, no Focus timer. */
static void normal(void)
{
    settings_init(&settings, nullptr);
    focus_init(&focus, 25);
    now = (time_rec_t){.hour = 17, .minute = 30};
    weather = (weather_rec_t){.code = {true, 3}};
    telemetry_init(&sys);
    opt_f32_set(&sys.cpu_temp, 65.0f);
    opt_f32_set(&sys.gpu_temp, 74.0f);
    stocks = (stocks_rec_t){.count = 5};
    for (int i = 0; i < stocks.count; i++) {
        stocks.s[i].have = true;
    }
    printer_rec_init(&printer);
    printer.state = PRINTER_RUNNING;
    printer.remaining_min = 83;
    flights = (flights_rec_t){.count = 3};
    in = (home_input_t){.settings = &settings, .focus = &focus, .time = &now, .weather = &weather, .sys = &sys,
                        .stocks = &stocks, .printer = &printer, .flights = &flights};
}

static home_rows_t decide(void)
{
    home_rows_t r;
    home_rows_decide(&in, &r);
    assert(r.top.count >= 1 && r.top.count <= 2 && r.bottom.count <= 2);
    assert(r.top.lit == HOME_LIT_NONE || r.top.count == 1);       /* a lit row is one block */
    assert(r.bottom.lit == HOME_LIT_NONE || r.bottom.count == 1);
    return r;
}

static bool row(const home_row_t *got, home_block_t a, home_block_t b)
{
    int count = a == HOME_BLOCK_NONE ? 0 : b == HOME_BLOCK_NONE ? 1 : 2;
    return got->count == count && got->block[0] == a && got->block[1] == b;
}

#define TOP(a, b)    row(&r.top, HOME_BLOCK_##a, HOME_BLOCK_##b)
#define BOTTOM(a, b) row(&r.bottom, HOME_BLOCK_##a, HOME_BLOCK_##b)

static void start_focus(void)
{
    focus_toggle(&focus, 0);
}

static void finish_focus(void)
{
    start_focus();
    assert(focus_tick(&focus, 25 * 60'000));
}

static void nothing_below(void)
{
    printer.state = PRINTER_IDLE;
    flights.count = 0;
}

/* The table of section 7, row by row. */
static void test_the_table(void)
{
    normal();
    home_rows_t r = decide();
    assert(TOP(PC, STOCKS) && BOTTOM(PRINT, PLANE) && r.stock_count == HOME_STOCKS_MAX);
    assert(r.top.lit == HOME_LIT_NONE && r.bottom.lit == HOME_LIT_NONE && r.weather == HOME_DATA_READY);

    normal();   /* Focus runs, printing */
    start_focus();
    r = decide();
    assert(TOP(PC, STOCKS) && BOTTOM(PRINT, FOCUS));

    normal();   /* Focus runs or is paused, not printing */
    start_focus();
    printer.state = PRINTER_IDLE;
    r = decide();
    assert(TOP(PC, STOCKS) && BOTTOM(FOCUS, PLANE));
    focus_toggle(&focus, 1'000);
    r = decide();
    assert(focus.state == FOCUS_PAUSED && BOTTOM(FOCUS, PLANE));

    normal();   /* PC off */
    in.sys_age = REC_OFFLINE;
    r = decide();
    assert(TOP(DAYS, STOCKS) && BOTTOM(PRINT, PLANE));
    printer.state = PRINTER_IDLE;   /* one block alone takes the row */
    r = decide();
    assert(TOP(DAYS, STOCKS) && BOTTOM(PLANE, NONE));

    normal();   /* nothing going on */
    in.sys = nullptr;
    nothing_below();
    r = decide();
    assert(TOP(DAYS, NONE) && BOTTOM(STOCKS, NONE) && r.stock_count == 4);

    normal();   /* PC too hot */
    opt_f32_set(&sys.gpu_temp, 91.2f);
    r = decide();
    assert(TOP(PC, NONE) && r.top.lit == HOME_LIT_PC_HOT && r.hot_gpu && r.hot_temp == 91 && r.hot_limit == 85);
    assert(BOTTOM(PRINT, PLANE) && r.bottom.lit == HOME_LIT_NONE && r.stock_count == 0);

    normal();   /* print nearly done */
    printer.remaining_min = HOME_PRINT_NEAR_MIN;
    r = decide();
    assert(TOP(PC, STOCKS) && BOTTOM(PRINT, NONE) && r.bottom.lit == HOME_LIT_PRINT_NEAR);
    printer.remaining_min = HOME_PRINT_NEAR_MIN + 1;
    assert(decide().bottom.lit == HOME_LIT_NONE);
    printer.remaining_min = -1;   /* unknown is not 0 */
    assert(decide().bottom.lit == HOME_LIT_NONE);

    normal();   /* Focus time is up, until tapped */
    finish_focus();
    r = decide();
    assert(TOP(PC, STOCKS) && BOTTOM(FOCUS, NONE) && r.bottom.lit == HOME_LIT_FOCUS_UP);
    focus_dismiss(&focus);
    r = decide();
    assert(BOTTOM(PRINT, PLANE) && r.bottom.lit == HOME_LIT_NONE);
}

static void test_who_wins_the_bottom_row(void)
{
    normal();
    printer.state = PRINTER_PAUSED;
    printer.remaining_min = 2;
    home_rows_t r = decide();
    assert(BOTTOM(PRINT, NONE) && r.bottom.lit == HOME_LIT_PRINT_PAUSED);
    printer.state = PRINTER_FAILED;
    assert(decide().bottom.lit == HOME_LIT_PRINT_FAILED);
    finish_focus();
    r = decide();
    assert(BOTTOM(FOCUS, NONE) && r.bottom.lit == HOME_LIT_FOCUS_UP);

    normal();   /* a running timer does not push an alert away */
    start_focus();
    printer.state = PRINTER_PAUSED;
    r = decide();
    assert(BOTTOM(PRINT, NONE) && r.bottom.lit == HOME_LIT_PRINT_PAUSED);

    normal();   /* a finished print is not "printing" */
    printer.state = PRINTER_FINISHED;
    printer.remaining_min = 0;
    r = decide();
    assert(BOTTOM(PLANE, NONE) && r.bottom.lit == HOME_LIT_NONE);
    printer.state = PRINTER_PREPARE;   /* about to start: shown, never "nearly done" */
    r = decide();
    assert(BOTTOM(PRINT, PLANE) && r.bottom.lit == HOME_LIT_NONE);
}

static void test_two_alerts_at_once(void)
{
    normal();
    opt_f32_set(&sys.cpu_temp, 95.0f);
    printer.state = PRINTER_PAUSED;
    home_rows_t r = decide();
    assert(TOP(PC, NONE) && r.top.lit == HOME_LIT_PC_HOT && !r.hot_gpu && r.hot_temp == 95);
    assert(BOTTOM(PRINT, NONE) && r.bottom.lit == HOME_LIT_PRINT_PAUSED);
}

static void test_the_heat_limit(void)
{
    normal();
    opt_f32_set(&sys.gpu_temp, 84.4f);   /* shown as 84 */
    assert(decide().top.lit == HOME_LIT_NONE);
    opt_f32_set(&sys.gpu_temp, 84.6f);   /* shown as 85 */
    assert(decide().top.lit == HOME_LIT_PC_HOT);
    assert(settings_set(&settings, "home.hot", 2, 0) == SET_OK);
    assert(decide().top.lit == HOME_LIT_NONE);
    opt_f32_clear(&sys.gpu_temp);
    opt_f32_clear(&sys.cpu_temp);
    home_rows_t r = decide();   /* no temperatures: a PC, not a hot one */
    assert(TOP(PC, STOCKS) && r.top.lit == HOME_LIT_NONE);
}

static void test_missing_and_old(void)
{
    normal();   /* first start: nothing heard */
    in = (home_input_t){.settings = &settings};
    home_rows_t r = decide();
    assert(TOP(DAYS, NONE) && r.top.data[0] == HOME_DATA_LOADING && r.weather == HOME_DATA_LOADING);
    assert(BOTTOM(STOCKS, NONE) && r.bottom.data[0] == HOME_DATA_LOADING && !r.precip_until.valid);

    normal();   /* stale records stay, dimmed; printer and planes that went quiet leave */
    in.weather_age = REC_OFFLINE;
    in.stocks_age = REC_STALE;
    in.sys_age = REC_STALE;
    in.printer_age = REC_STALE;
    in.flights_age = REC_OFFLINE;
    r = decide();
    assert(TOP(PC, STOCKS) && r.top.data[0] == HOME_DATA_OLD && r.top.data[1] == HOME_DATA_OLD);
    assert(BOTTOM(PRINT, NONE) && r.bottom.data[0] == HOME_DATA_OLD && r.weather == HOME_DATA_OLD);
    in.printer_age = REC_OFFLINE;
    r = decide();
    assert(TOP(PC, NONE) && BOTTOM(STOCKS, NONE) && r.bottom.data[0] == HOME_DATA_OLD);

    normal();   /* a list whose quotes have not arrived */
    for (int i = 0; i < stocks.count; i++) {
        stocks.s[i].have = false;
    }
    assert(decide().top.data[1] == HOME_DATA_LOADING);
}

static void test_stocks_off_or_empty(void)
{
    for (int way = 0; way < 2; way++) {
        normal();
        if (way == 0) {
            assert(settings_set(&settings, "home.stocks", 0, 0) == SET_OK);
        } else {
            settings_set_watchlist(&settings, nullptr, 0, 0);
        }
        home_rows_t r = decide();
        assert(TOP(PC, NONE) && BOTTOM(PRINT, PLANE) && r.stock_count == 0);
        nothing_below();   /* the next days fill the bottom row */
        r = decide();
        assert(TOP(PC, NONE) && BOTTOM(DAYS, NONE));
        in.sys = nullptr;   /* and with the PC off too, the days have the whole height */
        r = decide();
        assert(TOP(DAYS, NONE) && BOTTOM(NONE, NONE));
    }
    normal();   /* a short list */
    const char *two[] = {"AAPL", "NVDA"};
    settings_set_watchlist(&settings, two, 2, 0);
    assert(decide().stock_count == 2);
}

static void test_print_without_a_plane(void)
{
    normal();
    flights.count = 0;
    home_rows_t r = decide();
    assert(TOP(PC, STOCKS) && BOTTOM(PRINT, NONE) && r.bottom.lit == HOME_LIT_NONE);
}

static void test_switches(void)
{
    normal();   /* hidden means hidden, warnings included */
    opt_f32_set(&sys.gpu_temp, 99.0f);
    printer.state = PRINTER_FAILED;
    assert(settings_set(&settings, "home.pc", 0, 0) == SET_OK);
    assert(settings_set(&settings, "home.printer", 0, 0) == SET_OK);
    home_rows_t r = decide();
    assert(TOP(DAYS, STOCKS) && r.top.lit == HOME_LIT_NONE && BOTTOM(PLANE, NONE) && r.bottom.lit == HOME_LIT_NONE);
    assert(settings_set(&settings, "home.plane", 0, 0) == SET_OK);
    r = decide();
    assert(TOP(DAYS, NONE) && BOTTOM(STOCKS, NONE));
}

static void test_until(void)
{
    normal();
    weather.code = (opt_i16_t){true, 73};
    for (int i = 0; i < WEATHER_HOURS; i++) {
        weather.hours[i] = (weather_hour_t){.minute = {true, (int16_t)((17 + i) % 24 * 60)},
                                            .code = {true, (int16_t)(i < 5 ? 73 : 3)}};
    }
    home_rows_t r = decide();
    assert(r.precip_until.valid && r.precip_until.v == 22 * 60);
    in.weather_age = REC_STALE;
    assert(!decide().precip_until.valid);
}

int main(void)
{
    test_the_table();
    test_who_wins_the_bottom_row();
    test_two_alerts_at_once();
    test_the_heat_limit();
    test_missing_and_old();
    test_stocks_off_or_empty();
    test_print_without_a_plane();
    test_switches();
    test_until();
    printf("test_home_rows: ok\n");
    return 0;
}
