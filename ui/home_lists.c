/* Home: the next days and the stocks. */
#include "home_blocks.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "chart.h"
#include "clockfmt.h"
#include "stocks/stocks_fetch.h"
#include "text.h"
#include "weather_picture.h"

/* ---- the next days ---- */

constexpr int DAY_PICTURE = 80;
constexpr int DAY_PICTURE_LOW = 48;    /* in the bottom row */
constexpr int DAY_H = 236;             /* the names and the temperatures stand no further apart than this */
constexpr int DAY_EDGE_WIDE = 105;     /* from the block's side to the middle of the first column */
constexpr int DAY_EDGE = 68;

static struct {
    struct {
        lv_obj_t *name, *picture, *high, *low;
    } day[WEATHER_DAYS];
    bool old, loading;
} dy;

void home_days_build(home_canvas_t *c, layout_rect_t at, home_data_t data)
{
    home_ink_t ink = home_ink(data, STYLE_QUIET);
    dy.old = data == HOME_DATA_OLD;
    dy.loading = data == HOME_DATA_LOADING;
    home_block(c, at, BLOCK_NORMAL, GRID_BLOCK_RADIUS, dy.old);
    bool wide = at.w >= GRID_HOME_TOP_ROW.w;   /* room for both temperatures on one line */
    int edge = wide ? DAY_EDGE_WIDE : DAY_EDGE, room = at.w - 2 * edge;
    int size = at.h < GRID_HOME_TOP_ROW.h ? DAY_PICTURE_LOW : DAY_PICTURE;
    if (at.h > DAY_H) {
        at.y += (at.h - DAY_H) / 2;
        at.h = DAY_H;
    }
    int middle = at.y + (at.h - (wide ? 0 : 28)) / 2 + 1;
    int last = at.y + at.h - 23;
    for (int i = 0; i < WEATHER_DAYS; i++) {
        int x = at.x + edge + room * i / (WEATHER_DAYS - 1);
        if (dy.loading) {
            home_shape(c, x - 28, at.y + 19, 56, 22, false);
            home_shape(c, x - 35, at.y + at.h / 2 - 33, 70, 64, false);
            home_shape(c, x - 38, at.y + at.h - 43, 76, 24, false);
            continue;
        }
        dy.day[i].name = home_words(c, x, at.y + 38, LV_TEXT_ALIGN_CENTER, STYLE_BODY, ink.text);
        dy.day[i].picture = weather_still_create(c->page, x - size / 2, middle - size / 2, size);
        dy.day[i].high = home_words(c, wide ? x - 4 : x, wide ? last : last - 28, wide ? LV_TEXT_ALIGN_RIGHT : LV_TEXT_ALIGN_CENTER,
                                    STYLE_BODY, ink.text);
        dy.day[i].low = home_words(c, wide ? x + 4 : x, last, wide ? LV_TEXT_ALIGN_LEFT : LV_TEXT_ALIGN_CENTER, STYLE_BODY, ink.quiet);
    }
}

static void set_degrees(lv_obj_t *label, opt_i16_t tenths, bool fahrenheit)
{
    char words[12] = "--";
    if (tenths.valid) {
        snprintf(words, sizeof words, "%d\xC2\xB0", weather_degrees(tenths.v, fahrenheit));
    }
    text_set(label, words);
}

void home_days_refresh(const weather_rec_t *weather, bool fahrenheit)
{
    for (int i = 0; i < WEATHER_DAYS && !dy.loading; i++) {
        const weather_day_t *d = &weather->days[i];
        char name[4];
        snprintf(name, sizeof name, "%.3s", d->weekday.valid ? clockfmt_weekday(d->weekday.v) : "--");
        text_set(dy.day[i].name, name);
        weather_still_set(dy.day[i].picture, weather_glyph(d->code, (opt_i16_t){}), dy.old);
        set_degrees(dy.day[i].high, d->high, fahrenheit);
        set_degrees(dy.day[i].low, d->low, fahrenheit);
    }
}

/* ---- stocks ---- */

constexpr int ROW_PITCH = 58;          /* four rows fill the block, fewer stand in its middle */
constexpr int SYMBOL_W = 84;           /* a longer one takes the place of its line */
constexpr int SYMBOL_WIDE_W = 154;
constexpr int SPARK_W = 66;
constexpr int SPARK_H = 38;
constexpr int TILE_SPARK_H = 46;
constexpr int TILE_PAD = 17;

static struct {
    struct {
        lv_obj_t *symbol, *spark, *price, *percent;
        bool      wide;          /* the symbol is */
    } row[HOME_STOCKS_MAX];
    int        count;
    bool       old, loading;
    home_ink_t ink;
} st;

void home_stocks_build(home_canvas_t *c, layout_rect_t at, home_data_t data, int count, bool tiles)
{
    st.count = count;
    st.old = data == HOME_DATA_OLD;
    st.loading = data == HOME_DATA_LOADING;
    st.ink = home_ink(data, STYLE_QUIET);
    if (!tiles) {
        home_block(c, at, BLOCK_NORMAL, GRID_BLOCK_RADIUS, st.old);
    }
    for (int i = 0; i < count; i++) {
        if (!tiles) {
            int y = at.y + ROW_PITCH * (2 * i + HOME_STOCKS_MAX - count) / 2;
            st.row[i].symbol = home_words(c, at.x + 21, y + 39, LV_TEXT_ALIGN_LEFT, STYLE_BODY, st.ink.text);
            text_limit(st.row[i].symbol, SYMBOL_W);
            st.row[i].wide = false;
            st.row[i].spark = chart_create(c->page, at.x + 111, y + 12, SPARK_W, SPARK_H, CHART_SPARK);
            st.row[i].price = nullptr;
            st.row[i].percent = home_words(c, at.x + at.w - 21, y + 39, LV_TEXT_ALIGN_RIGHT, STYLE_BODY, st.ink.quiet);
            continue;
        }
        int x = at.x + (at.w + GRID_TILE_GAP) * i / count, end = at.x + (at.w + GRID_TILE_GAP) * (i + 1) / count - GRID_TILE_GAP;
        layout_rect_t tile = {(int16_t)x, at.y, (int16_t)(end - x), at.h};
        home_block(c, tile, BLOCK_NORMAL, GRID_TILE_RADIUS, st.old);
        st.row[i].wide = false;
        st.row[i].symbol = home_words(c, x + TILE_PAD, at.y + 37, LV_TEXT_ALIGN_LEFT, STYLE_BODY, st.ink.text);
        text_limit(st.row[i].symbol, tile.w - 2 * TILE_PAD);
        st.row[i].spark = chart_create(c->page, x + TILE_PAD, at.y + 50, tile.w - 2 * TILE_PAD, TILE_SPARK_H, CHART_SPARK);
        st.row[i].price = home_words(c, x + TILE_PAD, at.y + 124, LV_TEXT_ALIGN_LEFT, STYLE_BODY, st.ink.text);
        st.row[i].percent = home_words(c, x + TILE_PAD, at.y + 148, LV_TEXT_ALIGN_LEFT, STYLE_LABEL, st.ink.quiet);
    }
}

/* The day's line across the hours the provider draws, as on the Stocks page: a point for every five minutes. */
static void set_spark(lv_obj_t *spark, const stock_t *s, bool extended, lv_color_t color)
{
    static float points[STOCK_SLOTS];   /* 1 KB: off the stack */
    size_t n = 0;
    const session_row_t *rows = stocks_sessions(stocks_market(s->symbol), &n);
    stock_axis_t axis = stocks_axis(rows, n, stocks_trend_sessions(stocks_market(s->symbol)), extended);
    int first = axis.from_min / STOCK_SLOT_MIN, count = (axis.to_min - axis.from_min) / STOCK_SLOT_MIN;
    for (int i = 0; i < count; i++) {
        int32_t cents = s->series[first + i];
        points[i] = cents > 0 ? (float)cents : NAN;
    }
    chart_set(spark, &(chart_data_t){.values = points, .count = (size_t)count, .base = s->base.valid ? (float)s->base.v : NAN,
                                     .color = {color, color}, .dim = st.old});
}

/* The quote of `symbol`. By name: after the list changed, the record keeps the old order until the next fetch. */
static const stock_t *quote_of(const stocks_rec_t *stocks, const char *symbol)
{
    for (int i = 0; stocks != nullptr && i < stocks->count; i++) {
        if (stocks->s[i].have && strcmp(stocks->s[i].symbol, symbol) == 0) {
            return &stocks->s[i];
        }
    }
    return nullptr;
}

void home_stocks_refresh(const stocks_rec_t *stocks, const settings_t *settings)
{
    for (int i = 0; i < st.count; i++) {
        const char *symbol = settings_watch_symbol(settings, i);
        text_set(st.row[i].symbol, symbol);
        bool wide = st.row[i].price == nullptr && text_width(STYLE_BODY, symbol) > SYMBOL_W;
        if (wide != st.row[i].wide) {
            st.row[i].wide = wide;
            text_limit(st.row[i].symbol, wide ? SYMBOL_WIDE_W : SYMBOL_W);
        }
        const stock_t *s = quote_of(stocks, symbol);
        char words[16];
        if (st.row[i].price != nullptr) {
            snprintf(words, sizeof words, "--");
            if (s != nullptr && s->price.valid) {
                stocks_fmt_price(words, sizeof words, s->price.v);
            }
            text_set(st.row[i].price, words);
        }
        lv_color_t color = s == nullptr || !s->pct.valid ? STYLE_QUIET : s->pct.v < 0 ? STYLE_DOWN : STYLE_UP;
        snprintf(words, sizeof words, "--");
        if (s != nullptr && s->pct.valid) {
            stocks_fmt_pct(words, sizeof words, s->pct.v);
        }
        text_set(st.row[i].percent, words);
        text_set_color(st.row[i].percent, st.old ? style_dim(color, STYLE_BACKGROUND) : color);
        lv_obj_set_hidden(st.row[i].spark, s == nullptr || wide);
        if (s != nullptr && !wide) {
            set_spark(st.row[i].spark, s, settings->v.st_ext != 0, color);
        }
    }
}
