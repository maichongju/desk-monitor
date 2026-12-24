#include "home_page.h"

#include <stdio.h>
#include <string.h>

#include "clockfmt.h"
#include "home_blocks.h"
#include "home_text.h"
#include "menu.h"
#include "pages.h"
#include "shell.h"
#include "state_view.h"
#include "text.h"
#include "weather/weather_view.h"
#include "weather_picture.h"

/* The left block, measured from its top left corner. */
constexpr int CLOCK_X = 18;
constexpr int CLOCK_Y = 158;
constexpr int WORDS_X = 27;
constexpr int DATE_Y = 217;
constexpr int NOTE_RIGHT = 25;
constexpr int NOTE_GAP = 24;          /* the least room between the date and the orange clock */
constexpr int TEMPERATURE_X = 21;
constexpr int TEMPERATURE_Y = 330;
constexpr int FEELS_GAP = 16;
constexpr int FEELS_Y = 281;
constexpr int FEELS_VALUE_Y = 328;
constexpr int LINE_Y = 383;
constexpr int PICTURE = WEATHER_PICTURE - 2 * WEATHER_PICTURE_MARGIN;   /* what is seen of it at rest */
constexpr int PICTURE_X = 345;
constexpr int PICTURE_Y = 275;
constexpr int PULL_FROM = 80;         /* a pull down that starts above this opens the menu: there is no title bar here */

/* A layout is built once and stays until one of these changes. */
typedef struct {
    home_row_t top, bottom;
    int        stock_count;
    bool       hot_gpu, has_gpu;
    unsigned   services;              /* bit n: AI service n has numbers */
    int        hot_limit;
    home_data_t weather;
} layout_key_t;

static struct {
    settings_t   *settings;
    lv_obj_t     *tile;
    home_canvas_t canvas;
    layout_key_t  key;
    bool          built;
    home_memory_t memory;
    home_rows_t   rows;
    lv_obj_t     *clock, *date, *half, *note, *temperature, *feels_name, *feels, *line, *picture;
    int           minute;             /* on the clock now, -1 = none */
    /* The records, too large for the ui task's stack, and the versions they are of. */
    time_rec_t    time;
    weather_rec_t weather;
    sys_rec_t     sys;
    stocks_rec_t  stocks;
    printer_rec_t printer;
    flights_rec_t flights;
    usage_rec_t   usage;
    uint32_t      usage_age_ms;
    uint16_t      version[STORE_COUNT];
    bool          have[STORE_COUNT];
} hp = {.minute = -2};

/* ---- helpers of the blocks ---- */

void home_block(home_canvas_t *c, layout_rect_t at, block_look_t look, int radius, bool dim)
{
    if (c->count < BLOCK_MAX) {
        c->blocks[c->count++] = (block_t){.at = at, .look = look, .radius = (uint8_t)radius, .dim = dim};
    }
}

void home_shape(home_canvas_t *c, int x, int y, int w, int h, bool on_weather)
{
    if (c->count < BLOCK_MAX) {
        c->blocks[c->count++] = state_view_shape(x, y, w, h, on_weather);
    }
}

home_ink_t home_ink(home_data_t data, lv_color_t quiet)
{
    if (data != HOME_DATA_OLD) {
        return (home_ink_t){STYLE_TEXT, quiet};
    }
    return (home_ink_t){style_dim(STYLE_TEXT, STYLE_BACKGROUND), style_dim(quiet, STYLE_BACKGROUND)};
}

lv_obj_t *home_words(home_canvas_t *c, int x, int baseline, lv_text_align_t align, style_text_t style, lv_color_t color)
{
    return text_at(c->page, x, baseline, align, style, color);
}

/* ---- the left block ---- */

static void build_now(home_canvas_t *c)
{
    const layout_rect_t at = GRID_HOME_NOW;
    home_data_t data = hp.rows.weather;
    bool old = data == HOME_DATA_OLD;
    /* The block itself stays bright with its clock, so old words are mixed with its colour. */
    lv_color_t words = old ? style_dim(STYLE_TEXT, STYLE_WEATHER_UNDER) : STYLE_TEXT;
    lv_color_t quiet = old ? style_dim(STYLE_QUIET_WEATHER, STYLE_WEATHER_UNDER) : STYLE_QUIET_WEATHER;
    home_block(c, at, BLOCK_UNKNOWN, GRID_BLOCK_RADIUS, false);   /* the first: refresh_now() gives it the weather's look */
    if (data == HOME_DATA_LOADING) {
        home_shape(c, at.x + WORDS_X, 290, 150, 66, true);
        home_shape(c, at.x + WORDS_X, 370, 210, 30, true);
        home_shape(c, at.x + PICTURE_X, at.y + PICTURE_Y - 2, PICTURE, PICTURE, true);
    }
    hp.clock = home_words(c, at.x + CLOCK_X, at.y + CLOCK_Y, LV_TEXT_ALIGN_LEFT, STYLE_CLOCK, STYLE_TEXT);
    hp.date = home_words(c, at.x + WORDS_X, at.y + DATE_Y, LV_TEXT_ALIGN_LEFT, STYLE_TITLE, STYLE_TEXT);
    hp.half = home_words(c, at.x + at.w - NOTE_RIGHT, at.y + DATE_Y, LV_TEXT_ALIGN_RIGHT, STYLE_BODY, STYLE_QUIET_WEATHER);
    hp.note = state_view_old(c->page, nullptr);
    lv_obj_align(hp.note, LV_ALIGN_TOP_RIGHT, at.x + at.w - NOTE_RIGHT - LAYOUT_SCREEN_W, at.y + DATE_Y - 26);
    if (data != HOME_DATA_LOADING) {
        hp.temperature = home_words(c, at.x + TEMPERATURE_X, at.y + TEMPERATURE_Y, LV_TEXT_ALIGN_LEFT, STYLE_BIGGEST, words);
        hp.feels_name = home_words(c, 0, at.y + FEELS_Y, LV_TEXT_ALIGN_LEFT, STYLE_BODY, quiet);
        text_set(hp.feels_name, "Feels");
        hp.feels = home_words(c, 0, at.y + FEELS_VALUE_Y, LV_TEXT_ALIGN_LEFT, STYLE_LARGE, words);
        hp.line = home_words(c, at.x + WORDS_X, at.y + LINE_Y, LV_TEXT_ALIGN_LEFT, STYLE_TITLE, words);
        text_limit(hp.line, PICTURE_X - WORDS_X - 10);
        hp.picture = weather_picture_create(c->page, at.x + PICTURE_X + PICTURE + WEATHER_PICTURE_MARGIN - WEATHER_PICTURE,
                                            at.y + PICTURE_Y - WEATHER_PICTURE_MARGIN, WEATHER_PICTURE, WEATHER_ALIGN_RIGHT);
    }
    hp.minute = -2;
}

/* The date, shortened until it leaves the orange clock beside it alone. */
static void set_date(int room)
{
    char words[40] = "";
    const time_rec_t *t = &hp.time;
    const char *day = clockfmt_weekday(t->weekday), *month = clockfmt_month(t->month);
    if (hp.have[STORE_TIME] && t->day > 0) {
        snprintf(words, sizeof words, "%s %d %s", day, t->day, month);
        if (text_width(STYLE_TITLE, words) > room) {
            snprintf(words, sizeof words, "%s %d %.3s", day, t->day, month);
        }
        if (text_width(STYLE_TITLE, words) > room) {
            snprintf(words, sizeof words, "%.3s %d %.3s", day, t->day, month);
        }
    }
    text_set(hp.date, words);
}

static void refresh_clock(void)
{
    bool use24 = hp.settings->v.time_fmt != TIME_FMT_12H;
    char time[16], half[4], note[40] = "";
    clockfmt_time(time, sizeof time, half, sizeof half, hp.have[STORE_TIME] ? hp.time.hour : -1, hp.time.minute, use24);
    text_set(hp.clock, time);
    if (hp.rows.note != HOME_NOTE_NONE) {
        clockfmt_old_note(note, sizeof note, hp.rows.note_age_ms, hp.rows.note == HOME_NOTE_NO_WIFI);
    }
    state_view_old_set(hp.note, note[0] != '\0' ? note : nullptr);
    text_set(hp.half, note[0] != '\0' ? "" : half);
    const char *beside = note[0] != '\0' ? note : half;
    int taken = beside[0] != '\0' ? text_width(STYLE_BODY, beside) + NOTE_GAP + (note[0] != '\0' ? STYLE_ICON_24 + 8 : 0) : 0;
    set_date(GRID_HOME_NOW.w - WORDS_X - NOTE_RIGHT - taken);
    hp.minute = hp.have[STORE_TIME] ? time_rec_minute(&hp.time) : -1;
}

static void set_degrees(lv_obj_t *label, opt_i16_t tenths)
{
    char words[12];
    weather_degrees_text(words, sizeof words, tenths, weather_use_fahrenheit(hp.settings));
    text_set(label, words);
}

static void refresh_now(void)
{
    if (hp.rows.weather == HOME_DATA_LOADING) {
        return;
    }
    const weather_rec_t *w = &hp.weather;
    bool old = hp.rows.weather == HOME_DATA_OLD;
    set_degrees(hp.temperature, w->temp);
    set_degrees(hp.feels, w->feels);
    lv_obj_update_layout(hp.temperature);
    int x = GRID_HOME_NOW.x + TEMPERATURE_X + (int)lv_obj_get_width(hp.temperature) + FEELS_GAP;
    if (lv_obj_get_x_aligned(hp.feels) != x) {
        lv_obj_set_x(hp.feels_name, x);
        lv_obj_set_x(hp.feels, x);
    }
    char line[40];
    home_weather_line(line, sizeof line, w->code, w->is_day, hp.rows.precip_until, hp.settings->v.time_fmt != TIME_FMT_12H);
    text_set(hp.line, line);
    opt_i16_t minute = {.valid = hp.have[STORE_TIME] && hp.time.hour >= 0, .v = (int16_t)time_rec_minute(&hp.time)};
    bool dark = weather_is_dark(w, minute);
    weather_glyph_t kind = weather_glyph(w->code, (opt_i16_t){true, !dark});
    block_look_t look = weather_block_look(kind, dark);
    if (hp.canvas.blocks[0].look != look) {
        hp.canvas.blocks[0].look = look;
        block_page_set(hp.canvas.page, hp.canvas.blocks, (size_t)hp.canvas.count);
    }
    weather_picture_set(hp.picture, kind, old);
}

/* ---- the rows ---- */

static void build_block(home_canvas_t *c, const home_row_t *row, int index, layout_rect_t at, bool tiles)
{
    home_data_t data = row->data[index];
    switch (row->block[index]) {
    case HOME_BLOCK_PC:
        if (row->lit == HOME_LIT_PC_HOT) {
            home_pc_build_hot(c, at, data, &hp.rows, hp.key.has_gpu);
        } else {
            home_pc_build(c, at, data, hp.key.has_gpu);
        }
        break;
    case HOME_BLOCK_DAYS:
        home_days_build(c, at, data);
        break;
    case HOME_BLOCK_STOCKS:
        home_stocks_build(c, at, data, hp.rows.stock_count, tiles);
        break;
    case HOME_BLOCK_PRINT:
        home_print_build(c, at, data, row->lit);
        break;
    case HOME_BLOCK_PLANE:
        home_plane_build(c, at, data);
        break;
    case HOME_BLOCK_FOCUS:
        home_focus_build(c, at, row->lit == HOME_LIT_FOCUS_UP);
        break;
    case HOME_BLOCK_USAGE:
        home_usage_build(c, at, data, &hp.usage);
        break;
    case HOME_BLOCK_NONE:
        break;
    }
}

/* Two blocks share the row: the bottom one in halves, the top one by GRID_HOME_TOP_FIRST_W. */
static layout_rect_t place(const home_row_t *row, int index, layout_rect_t at, int first_w)
{
    if (row->count < 2) {
        return at;
    }
    int x = index == 0 ? 0 : first_w + GRID_GAP;
    return (layout_rect_t){(int16_t)(at.x + x), at.y, (int16_t)(index == 0 ? first_w : at.w - x), at.h};
}

static layout_rect_t place_top(int index)
{
    layout_rect_t at = GRID_HOME_TOP_ROW;
    if (hp.rows.bottom.count == 0) {
        at.h = GRID_BOTTOM - GRID_TOP_HOME;   /* nothing below */
    }
    return place(&hp.rows.top, index, at, GRID_HOME_TOP_FIRST_W);
}

static layout_rect_t place_bottom(int index)
{
    return place(&hp.rows.bottom, index, GRID_HOME_BOTTOM_ROW, (GRID_HOME_BOTTOM_ROW.w - GRID_GAP) / 2);
}

static void build(void)
{
    home_canvas_t *c = &hp.canvas;
    lv_obj_clean(c->page);
    c->count = 0;
    build_now(c);
    for (int i = 0; i < hp.rows.top.count; i++) {
        build_block(c, &hp.rows.top, i, place_top(i), false);
    }
    for (int i = 0; i < hp.rows.bottom.count; i++) {
        build_block(c, &hp.rows.bottom, i, place_bottom(i), true);
    }
    block_page_set(c->page, c->blocks, (size_t)c->count);
}

static void refresh_block(home_block_t block)
{
    const settings_t *s = hp.settings;
    bool use24 = s->v.time_fmt != TIME_FMT_12H;
    switch (block) {
    case HOME_BLOCK_PC:
        home_pc_refresh(&hp.sys, &hp.rows, weather_use_fahrenheit(hp.settings));
        break;
    case HOME_BLOCK_DAYS:
        home_days_refresh(&hp.weather, weather_use_fahrenheit(s));
        break;
    case HOME_BLOCK_STOCKS:
        home_stocks_refresh(hp.have[STORE_STOCKS] ? &hp.stocks : nullptr, s);
        break;
    case HOME_BLOCK_PRINT:
        home_print_refresh(&hp.printer, hp.minute, use24);
        break;
    case HOME_BLOCK_PLANE:
        home_plane_refresh(&hp.flights, (int)s->v.fl_units);
        break;
    case HOME_BLOCK_FOCUS:
        home_focus_refresh(shell_focus(), use24);
        break;
    case HOME_BLOCK_USAGE:
        home_usage_refresh(&hp.usage, hp.usage_age_ms, &hp.time, settings_zone(s), use24);
        break;
    case HOME_BLOCK_NONE:
        break;
    }
}

/* ---- touches ---- */

static bool inside(layout_rect_t r, lv_point_t p)
{
    return p.x >= r.x && p.x < r.x + r.w && p.y >= r.y && p.y < r.y + r.h;
}

/* A block opens its page; what only waits to be seen goes away. */
static void tapped(const home_row_t *row, int index)
{
    if (row->lit == HOME_LIT_FOCUS_UP) {
        focus_dismiss(shell_focus());
        return;
    }
    if (row->lit == HOME_LIT_PRINT_FAILED) {
        home_dismiss_failure(&hp.memory, &hp.printer);
        return;
    }
    switch (row->block[index]) {
    case HOME_BLOCK_PC:     shell_show_page(PAGE_SYSTEM); break;
    case HOME_BLOCK_DAYS:   shell_show_page(PAGE_WEATHER); break;
    case HOME_BLOCK_STOCKS: shell_show_page(PAGE_STOCKS); break;
    case HOME_BLOCK_PRINT:  shell_show_page(PAGE_PRINTER); break;
    case HOME_BLOCK_PLANE:  shell_show_page(PAGE_FLIGHTS); break;
    case HOME_BLOCK_FOCUS:  shell_show_menu(true); break;   /* the timer has no page: its buttons are there */
    case HOME_BLOCK_USAGE:  shell_show_page(PAGE_USAGE); break;
    case HOME_BLOCK_NONE:   break;
    }
}

static void clicked(lv_event_t *e)
{
    (void)e;
    lv_point_t p;
    lv_indev_get_point(lv_indev_active(), &p);
    if (inside(GRID_HOME_NOW, p)) {
        shell_show_page(PAGE_WEATHER);
        return;
    }
    for (int i = 0; i < hp.rows.top.count; i++) {
        if (inside(place_top(i), p)) {
            tapped(&hp.rows.top, i);
            return;
        }
    }
    for (int i = 0; i < hp.rows.bottom.count; i++) {
        if (inside(place_bottom(i), p)) {
            tapped(&hp.rows.bottom, i);
            return;
        }
    }
}

/* ---- the page ---- */

void home_page_build(lv_obj_t *tile, settings_t *settings)
{
    hp.settings = settings;
    hp.tile = tile;
    hp.canvas.page = block_page_create(tile);
    LV_ASSERT_MSG(hp.canvas.page != nullptr, "no memory for the Home page");
    lv_obj_set_clickable(hp.canvas.page, true);
    lv_obj_add_event_cb(hp.canvas.page, clicked, LV_EVENT_CLICKED, nullptr);
    menu_pull_from(hp.canvas.page, PULL_FROM);
}

/* Copies a record when it is newer than what is here; how fresh it is changes without a new one. */
static rec_freshness_t read(const store_t *store, store_id_t id, void *out, size_t size, uint32_t now_ms, uint32_t *age_ms)
{
    store_info_t info = {};
    if (!store_info(store, id, now_ms, &info) || info.src == SRC_NONE) {
        hp.have[id] = false;
        return REC_OFFLINE;
    }
    if (!hp.have[id] || hp.version[id] != info.version) {
        hp.have[id] = store_read(store, id, out, size, now_ms, &info);
        hp.version[id] = info.version;
    }
    if (age_ms != nullptr) {
        *age_ms = info.age_ms;
    }
    return info.freshness;
}

const home_memory_t *home_page_memory(void)
{
    return &hp.memory;
}

void home_page_refresh(const store_t *store, uint32_t now_ms)
{
    if (hp.canvas.page == nullptr) {
        return;
    }
    (void)read(store, STORE_TIME, &hp.time, sizeof hp.time, now_ms, nullptr);
    int minute = hp.have[STORE_TIME] ? time_rec_minute(&hp.time) : -1;
    if (hp.built && !lv_obj_is_visible(hp.canvas.page) && minute == hp.minute) {
        return;   /* once a minute is enough to keep what a swipe brings back up to date */
    }
    home_input_t in = {.settings = hp.settings, .focus = shell_focus(), .memory = &hp.memory, .wifi_lost = shell_wifi_lost()};
    in.weather_age = read(store, STORE_WEATHER, &hp.weather, sizeof hp.weather, now_ms, &in.weather_age_ms);
    in.sys_age = read(store, STORE_SYS, &hp.sys, sizeof hp.sys, now_ms, nullptr);
    in.stocks_age = read(store, STORE_STOCKS, &hp.stocks, sizeof hp.stocks, now_ms, &in.stocks_age_ms);
    in.printer_age = read(store, STORE_PRINTER, &hp.printer, sizeof hp.printer, now_ms, nullptr);
    in.flights_age = read(store, STORE_FLIGHTS, &hp.flights, sizeof hp.flights, now_ms, nullptr);
    in.usage_age_ms = 0;
    (void)read(store, STORE_USAGE, &hp.usage, sizeof hp.usage, now_ms, &in.usage_age_ms);
    hp.usage_age_ms = in.usage_age_ms;
    in.usage = hp.have[STORE_USAGE] ? &hp.usage : nullptr;
    in.time = hp.have[STORE_TIME] && hp.time.hour >= 0 ? &hp.time : nullptr;
    in.weather = hp.have[STORE_WEATHER] ? &hp.weather : nullptr;
    in.sys = hp.have[STORE_SYS] ? &hp.sys : nullptr;
    in.stocks = hp.have[STORE_STOCKS] ? &hp.stocks : nullptr;
    in.printer = hp.have[STORE_PRINTER] ? &hp.printer : nullptr;
    in.flights = hp.have[STORE_FLIGHTS] ? &hp.flights : nullptr;
    home_rows_decide(&in, &hp.rows);
    hp.memory = hp.rows.memory;

    layout_key_t key;
    memset(&key, 0, sizeof key);   /* compared byte by byte, padding included */
    key.top = hp.rows.top;
    key.bottom = hp.rows.bottom;
    key.stock_count = hp.rows.stock_count;
    key.hot_gpu = hp.rows.hot_gpu;
    key.hot_limit = hp.rows.hot_limit;
    key.weather = hp.rows.weather;
    for (int i = 0; in.usage != nullptr && i < USAGE_SERVICES; i++) {
        key.services |= hp.usage.service[i].have ? 1u << i : 0;
    }
    key.has_gpu = in.sys != nullptr && (hp.sys.gpu_usage.valid || hp.sys.gpu_temp.valid);
    if (!hp.built || memcmp(&key, &hp.key, sizeof key) != 0) {
        hp.key = key;
        hp.built = true;
        build();
    }
    refresh_clock();
    refresh_now();
    for (int i = 0; i < hp.rows.top.count; i++) {
        refresh_block(hp.rows.top.block[i]);
    }
    for (int i = 0; i < hp.rows.bottom.count; i++) {
        refresh_block(hp.rows.bottom.block[i]);
    }
}
