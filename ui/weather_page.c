#include "weather_page.h"

#include <stdio.h>
#include <string.h>

#include "block.h"
#include "clockfmt.h"
#include "pages.h"
#include "records.h"
#include "reload_icon.h"
#include "shell.h"
#include "state_view.h"
#include "text.h"
#include "weather_blocks.h"
#include "weather_picture.h"

/* The left block, measured from its top left corner. */
constexpr int WORDS_X = 25;
constexpr int TEMPERATURE_X = 20;
constexpr int RELOAD_RIGHT = 24;   /* the refresh icon, from the top right corner */
constexpr int RELOAD_TOP = 23;

/* The heights that grow when the title bar is away and the blocks are higher (layout.h). */
typedef struct {
    int16_t picture, temperature, condition, line;                         /* in the left block */
    int16_t shape_temperature, shape_condition, shape_line, shape_chart;   /* of the loading shapes; the last is a height */
    int16_t shape_side;                                                    /* added to those of the instruments */
} heights_t;

static const heights_t HEIGHTS[2] = {
    [true] = {23, 250, 312, 348, 176, 288, 328, 156, 0},
    [false] = {34, 278, 350, 390, 204, 326, 370, 200, 7},
};

/* The chart's own two words, and a day's tile. */
constexpr int CHART_WORDS_X = 23;
constexpr int CHART_WORDS_Y = 36;
constexpr int DAY_X = 15;
constexpr int DAY_NAME_Y = 34;
constexpr int DAY_PICTURE_X = 19;
constexpr int DAY_PICTURE_Y = 48;
constexpr int DAY_RAIN_Y = 71;
constexpr int DAY_DEGREES_Y = 109;

/* The first blocks of the page; loading shapes come after them. */
enum { AT_NOW, AT_CHART, AT_DAYS, AT_SIDE = AT_DAYS + WEATHER_VIEW_DAYS, AT_END = AT_SIDE + 3 };

/* What the page was last filled from. */
typedef struct {
    weather_state_t state;
    bool            bar;       /* the title bar stands over the page */
    uint16_t        version;
    int16_t         minute;    /* of the clock, -1 without one */
    int8_t          day;       /* whose hours the chart shows; 0 is the next 24 */
    bool            fahrenheit, mph, use24;
} shown_t;

static struct {
    settings_t   *settings;
    lv_obj_t     *page;
    block_t       blocks[BLOCK_MAX];
    int           count;
    bool          built;
    int8_t        day;
    page_reload_t reload;
    shown_t       shown;
    uint32_t      since;                /* when the page came on screen */
    lv_obj_t     *picture, *temperature, *condition, *feels, *range, *title, *line;
    struct {
        lv_obj_t *name, *picture, *rain, *high, *low;
    } days[WEATHER_VIEW_DAYS];
    /* Too large for the ui task's stack. */
    weather_rec_t   weather;
    weather_chart_t chart;
} wp;

/* The grid and the heights of the layout that is built. */
static const layout_grid_t *grid(void)
{
    return layout_grid(wp.shown.bar);
}

static const heights_t *heights(void)
{
    return &HEIGHTS[wp.shown.bar];
}

static layout_rect_t place_day(int index)
{
    layout_rect_t at = grid()->weather_day;
    at.x = (int16_t)(at.x + index * (at.w + GRID_TILE_GAP));
    return at;
}

/* ---- building a layout ---- */

static void block(layout_rect_t at, block_look_t look, int radius, bool old)
{
    wp.blocks[wp.count++] = (block_t){.at = at, .look = look, .radius = (uint8_t)radius, .dim = old};
}

static void shape(layout_rect_t in, int x, int y, int w, int h)
{
    LV_ASSERT_MSG(wp.count < BLOCK_MAX, "too many loading shapes");
    wp.blocks[wp.count++] = state_view_shape(in.x + x, in.y + y, w, h, in.x == grid()->weather_now.x);
}

static void build_blocks(bool old)
{
    block(grid()->weather_now, BLOCK_UNKNOWN, GRID_BLOCK_RADIUS, old);   /* fill_now() gives it the weather's look */
    block(grid()->weather_chart, BLOCK_NORMAL, GRID_BLOCK_RADIUS, old);
    for (int i = 0; i < WEATHER_VIEW_DAYS; i++) {
        block(place_day(i), BLOCK_NORMAL, GRID_TILE_RADIUS, old);
    }
    for (int i = 0; i < 3; i++) {
        block(weather_side_place(i, wp.shown.bar), BLOCK_NORMAL, GRID_BLOCK_RADIUS, old);
    }
}

static void build_shapes(void)
{
    const layout_rect_t now = grid()->weather_now, chart = grid()->weather_chart;
    const heights_t *y = heights();
    shape(now, WORDS_X, y->picture, 112, 112);
    shape(now, WORDS_X, y->shape_temperature, 150, 74);
    shape(now, WORDS_X, y->shape_condition, 200, 28);
    shape(now, WORDS_X, y->shape_line, 250, 22);
    shape(chart, CHART_WORDS_X, 17, 150, 22);
    shape(chart, CHART_WORDS_X, 58, chart.w - 2 * CHART_WORDS_X, y->shape_chart);
    for (int i = 0; i < WEATHER_VIEW_DAYS; i++) {
        shape(place_day(i), DAY_X, 16, 56, 22);
        shape(place_day(i), DAY_X, 52, grid()->weather_day.w - 2 * DAY_X, 56);
    }
    for (int i = 0; i < 3; i++) {
        layout_rect_t side = weather_side_place(i, wp.shown.bar);
        shape(side, 19, 20 + y->shape_side, 70, 20);
        shape(side, 19, 52 + y->shape_side, 110, 44);
    }
}

static lv_obj_t *words(layout_rect_t at, int x, int baseline, lv_text_align_t align, style_text_t style, lv_color_t color)
{
    return text_at(wp.page, at.x + x, at.y + baseline, align, style, color);
}

static void build_words(bool old)
{
    const layout_rect_t now = grid()->weather_now, chart = grid()->weather_chart;
    const heights_t *y = heights();
    constexpr lv_text_align_t LEFT = LV_TEXT_ALIGN_LEFT;
    constexpr lv_text_align_t RIGHT = LV_TEXT_ALIGN_RIGHT;
    lv_color_t text = weather_ink(STYLE_TEXT, old), quiet = weather_ink(STYLE_QUIET, old);
    lv_color_t quiet_now = weather_ink(STYLE_QUIET_WEATHER, old);

    wp.picture = weather_picture_create(wp.page, now.x + WORDS_X - WEATHER_PICTURE_MARGIN, now.y + y->picture - WEATHER_PICTURE_MARGIN,
                                        WEATHER_PICTURE, WEATHER_ALIGN_LEFT);
    wp.temperature = words(now, TEMPERATURE_X, y->temperature, LEFT, STYLE_BIGGEST, text);
    wp.condition = words(now, WORDS_X, y->condition, LEFT, STYLE_TITLE, text);
    text_limit(wp.condition, now.w - 2 * WORDS_X);
    wp.feels = words(now, WORDS_X, y->line, LEFT, STYLE_BODY, quiet_now);
    wp.range = words(now, now.w - WORDS_X, y->line, RIGHT, STYLE_BODY, quiet_now);

    page_reload_create(&wp.reload, PAGES_FEED_WEATHER, wp.page, now, RELOAD_RIGHT, RELOAD_TOP,
                       style_dim(STYLE_TEXT, STYLE_WEATHER_UNDER));
    wp.title = words(chart, CHART_WORDS_X, CHART_WORDS_Y, LEFT, STYLE_BODY, quiet);
    wp.line = words(chart, chart.w - CHART_WORDS_X, CHART_WORDS_Y, RIGHT, STYLE_BODY, text);
    weather_chart_build(wp.page, old, wp.shown.bar);

    for (int i = 0; i < WEATHER_VIEW_DAYS; i++) {
        layout_rect_t at = place_day(i);
        wp.days[i].name = words(at, DAY_X, DAY_NAME_Y, LEFT, STYLE_BODY, text);
        wp.days[i].picture = weather_still_create(wp.page, at.x + DAY_PICTURE_X, at.y + DAY_PICTURE_Y, WEATHER_STILL_SMALL);
        wp.days[i].rain = words(at, at.w - DAY_X, DAY_RAIN_Y, RIGHT, STYLE_LABEL, weather_ink(STYLE_RAIN, old));
        wp.days[i].high = words(at, DAY_X, DAY_DEGREES_Y, LEFT, STYLE_BODY, text);
        wp.days[i].low = words(at, at.w - DAY_X, DAY_DEGREES_Y, RIGHT, STYLE_BODY, quiet);
    }
    weather_side_build(wp.page, old, wp.shown.bar);
}

static void build(weather_state_t state)
{
    wp.reload.view = (reload_icon_t){};
    lv_obj_clean(wp.page);
    wp.count = 0;
    bool old = state == WEATHER_VIEW_OLD, no_wifi = state == WEATHER_VIEW_NO_WIFI;
    if (no_wifi || state == WEATHER_VIEW_NO_ANSWER) {
        block(grid()->page, BLOCK_NORMAL, GRID_BLOCK_RADIUS, false);
        (void)state_view_message(wp.page, &(state_view_message_t){
            .at = grid()->page,
            .sentence = no_wifi ? "No Wi-Fi" : "No weather yet",
            .hint = no_wifi ? "The weather comes by itself once the Wi-Fi is back."
                            : "The weather service does not answer. It is asked again by itself.",
            .icon = no_wifi ? ICON_WIFI : ICON_CLOCK,
        });
    } else {
        build_blocks(old);
        if (state == WEATHER_VIEW_LOADING) {
            build_shapes();
        } else {
            build_words(old);
        }
    }
    block_page_set(wp.page, wp.blocks, (size_t)wp.count);
}

/* ---- filling it ---- */

static void set_look(int index, block_look_t look)
{
    if (wp.blocks[index].look != look) {
        wp.blocks[index].look = look;
        block_page_set(wp.page, wp.blocks, (size_t)wp.count);
    }
}

static void fill_now(const shown_t *s, opt_i16_t minute)
{
    const weather_rec_t *w = &wp.weather;
    char a[12], b[12], line[32];
    weather_degrees_text(a, sizeof a, w->temp, s->fahrenheit);
    text_set(wp.temperature, a);
    bool dark = weather_is_dark(w, minute);
    opt_i16_t day = {.valid = true, .v = !dark};
    text_set(wp.condition, weather_condition(w->code, day));
    weather_degrees_text(a, sizeof a, w->feels, s->fahrenheit);
    snprintf(line, sizeof line, "Feels %s", a);
    text_set(wp.feels, line);
    weather_degrees_text(a, sizeof a, w->high, s->fahrenheit);
    weather_degrees_text(b, sizeof b, w->low, s->fahrenheit);
    snprintf(line, sizeof line, "%s / %s", a, b);
    text_set(wp.range, w->high.valid || w->low.valid ? line : "");
    weather_glyph_t kind = weather_glyph(w->code, day);
    set_look(AT_NOW, weather_block_look(kind, dark));
    weather_picture_set(wp.picture, kind, s->state == WEATHER_VIEW_OLD);
}

static const char *day_name(int day)
{
    opt_i16_t weekday = day == 0 ? (opt_i16_t){} : wp.weather.days[day - 1].weekday;
    return weekday.valid ? clockfmt_weekday(weekday.v) : "--";
}

static void fill_chart(const shown_t *s, opt_i16_t minute)
{
    char line[48];
    weather_chart(&wp.weather, s->day, minute, &wp.chart);
    weather_rain_line(line, sizeof line, &wp.weather, &wp.chart, s->use24);
    text_set(wp.title, s->day == 0 ? "Next 24 hours" : day_name(s->day));
    text_set(wp.line, line);
    weather_chart_refresh(&wp.chart, s->fahrenheit, s->use24);
}

static void fill_days(const shown_t *s, opt_i16_t minute)
{
    for (int i = 0; i < WEATHER_VIEW_DAYS; i++) {
        weather_day_t d = weather_day_tile(&wp.weather, i, minute);
        char text[12];
        snprintf(text, sizeof text, i == 0 ? "Today" : "%.3s", day_name(i));
        text_set(wp.days[i].name, text);
        weather_still_set(wp.days[i].picture, weather_glyph(d.code, (opt_i16_t){}), s->state == WEATHER_VIEW_OLD);
        text[0] = '\0';
        if (d.rain.valid) {
            snprintf(text, sizeof text, "%d%%", d.rain.v);
        }
        text_set(wp.days[i].rain, text);
        weather_degrees_text(text, sizeof text, d.high, s->fahrenheit);
        text_set(wp.days[i].high, text);
        weather_degrees_text(text, sizeof text, d.low, s->fahrenheit);
        text_set(wp.days[i].low, text);
    }
}

static void fill(const shown_t *s)
{
    opt_i16_t minute = {.valid = s->minute >= 0, .v = s->minute};
    for (int i = 0; i < WEATHER_VIEW_DAYS; i++) {
        set_look(AT_DAYS + i, i == s->day ? BLOCK_CHOSEN : BLOCK_NORMAL);
    }
    fill_now(s, minute);
    fill_chart(s, minute);
    fill_days(s, minute);
    weather_sun_t sun = weather_sun(&wp.weather, minute);
    weather_side_refresh(&wp.weather, &sun, s->mph, s->use24);
}

static void show(const shown_t *s)
{
    bool ready = s->state == WEATHER_VIEW_READY || s->state == WEATHER_VIEW_OLD;
    bool rebuild = !wp.built || s->state != wp.shown.state || s->bar != wp.shown.bar;
    wp.shown = *s;
    if (rebuild) {
        build(s->state);
        wp.built = true;
    }
    if (ready) {
        fill(s);
    }
    shell_bar_name(PAGE_WEATHER, ready ? wp.weather.city : "");
}

/* ---- the page ---- */

static void clicked(lv_event_t *e)
{
    (void)e;
    lv_point_t p;
    lv_indev_get_point(lv_indev_active(), &p);
    if (wp.shown.state != WEATHER_VIEW_READY && wp.shown.state != WEATHER_VIEW_OLD) {
        return;
    }
    for (int i = 0; i < WEATHER_VIEW_DAYS; i++) {
        layout_rect_t at = place_day(i);
        if (p.x >= at.x && p.x < at.x + at.w && p.y >= at.y && p.y < at.y + at.h) {
            shown_t s = wp.shown;
            s.day = wp.day = (int8_t)i;
            show(&s);   /* at once, not at the next refresh */
            return;
        }
    }
}

void weather_page_build(lv_obj_t *tile, settings_t *settings)
{
    wp.settings = settings;
    wp.page = block_page_create(tile);
    LV_ASSERT_MSG(wp.page != nullptr, "no memory for the Weather page");
    lv_obj_set_clickable(wp.page, true);
    lv_obj_add_event_cb(wp.page, clicked, LV_EVENT_CLICKED, nullptr);
}

static void refresh_note(const store_info_t *info, weather_state_t state)
{
    char note[40] = "";
    bool no_wifi = shell_wifi_lost();
    if (state == WEATHER_VIEW_OLD || (state == WEATHER_VIEW_READY && no_wifi)) {
        clockfmt_old_note(note, sizeof note, info->age_ms, no_wifi);
    }
    shell_bar_note(PAGE_WEATHER, note, true);
}

void weather_page_refresh(const store_t *store, uint32_t now_ms)
{
    if (wp.page == nullptr) {
        return;
    }
    page_reload_step(&wp.reload);
    store_info_t info = {};
    bool received = store_info(store, STORE_WEATHER, now_ms, &info) && info.src != SRC_NONE;
    time_rec_t time;
    shown_t s = {.version = info.version, .day = wp.day, .minute = -1, .bar = shell_bar_on(PAGE_WEATHER)};
    if (store_read(store, STORE_TIME, &time, sizeof time, now_ms, nullptr)) {
        s.minute = (int16_t)time_rec_minute(&time);
    }
    if (!lv_obj_is_visible(wp.page)) {
        wp.since = now_ms;
        if (wp.built && s.version == wp.shown.version && s.minute == wp.shown.minute && s.bar == wp.shown.bar) {
            return;   /* a new record and once a minute are enough to keep what a swipe brings back up to date */
        }
    }
    s.state = weather_view_state(received, info.freshness, shell_wifi_lost(), now_ms - wp.since);
    s.fahrenheit = weather_use_fahrenheit(wp.settings);
    s.mph = weather_use_mph(wp.settings);
    s.use24 = wp.settings->v.time_fmt != TIME_FMT_12H;
    refresh_note(&info, s.state);
    bool same = wp.built && s.bar == wp.shown.bar && s.state == wp.shown.state && s.version == wp.shown.version && s.minute == wp.shown.minute &&
                s.fahrenheit == wp.shown.fahrenheit && s.mph == wp.shown.mph && s.use24 == wp.shown.use24;
    if (same) {
        return;
    }
    if (received && (!wp.built || s.version != wp.shown.version)) {
        (void)store_read(store, STORE_WEATHER, &wp.weather, sizeof wp.weather, now_ms, &info);
        s.version = info.version;
    }
    show(&s);
}

bool weather_page_attention(void)
{
    return wp.built && wp.shown.state != WEATHER_VIEW_READY && wp.shown.state != WEATHER_VIEW_LOADING;
}
