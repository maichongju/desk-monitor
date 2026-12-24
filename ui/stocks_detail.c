/* The left side of the Stocks page: the chosen stock with its chart, and the five periods. */
#include "stocks_blocks.h"

#include <math.h>
#include <stdio.h>

#include "chart.h"
#include "clockfmt.h"
#include "reload_icon.h"
#include "stock_line.h"
#include "text.h"

/* The large block, measured from its top left corner. */
constexpr int PAD = 23;
constexpr int NAME_Y = 36;
constexpr int RELOAD_TOP = 16;      /* the refresh icon, at the right end of the name's line */
constexpr int RELOAD_ROOM = 38;     /* the icon and the gap before it: the market word stands this far left */
constexpr int NAME_GAP = 6;
constexpr int PRICE_Y = 113;
constexpr int CHANGE_GAP = 20;       /* from the price to the change beside it */
constexpr int PERCENT_Y = 81;
constexpr int MONEY_Y = 113;
constexpr int WORD_GAP = 5;          /* between a number and what belongs to it */
constexpr int CLOSE_WORD_Y = 78;
constexpr int CLOSE_Y = 107;
constexpr int PLOT_Y = 131;
constexpr int PLOT_DOT = 8;         /* the chart keeps this free at its right end for the dot */

/* A period's tile. */
constexpr int TILE_NARROW_W = 107;   /* the three in the middle; the two ranges share the rest */
constexpr int TILE_PAD = 19;
constexpr int RANGE_NAME_Y = 29;
constexpr int RANGE_Y = 76;
constexpr int TRACK_Y = 42;
constexpr int TRACK_H = 6;
constexpr int KNOB = 14;
constexpr int SPAN_NAME_Y = 33;
constexpr int SPAN_VALUE_Y = 72;

/* The chart, which is higher without the title bar (layout.h). */
typedef struct {
    int16_t plot_h, axis;
} heights_t;

static const heights_t HEIGHTS[2] = {[true] = {104, 257}, [false] = {148, 301}};

static struct {
    bool      loading, old, bar;
    page_reload_t reload;
    int       name_w;       /* the room of the name, 0 at first */
    lv_obj_t *symbol, *name, *session, *price, *percent, *money, *currency, *close_word, *close, *close_percent;
    lv_obj_t *chart, *note, *axis[STOCK_CHART_LABELS];
    struct {
        lv_obj_t *track, *knob, *low, *high;   /* the ranges */
        lv_obj_t *value;                       /* the others */
    } span[STOCK_SPAN_COUNT];
    stock_chart_t view;   /* 1.3 KB: off the stack */
} dt;

static bool is_range(int span)
{
    return span == STOCK_SPAN_DAY || span == STOCK_SPAN_52W;
}

static const layout_grid_t *grid(void)
{
    return layout_grid(dt.bar);
}

static layout_rect_t place_span(int span)
{
    layout_rect_t row = grid()->stocks_periods;
    int narrow = TILE_NARROW_W + GRID_TILE_GAP;
    int first = (row.w - 3 * narrow - GRID_TILE_GAP + 1) / 2;
    int from = span == 0 ? 0 : first + GRID_TILE_GAP + (span - 1) * narrow;
    int w = span == 0 ? first : is_range(span) ? row.w - from : TILE_NARROW_W;
    return (layout_rect_t){(int16_t)(row.x + from), row.y, (int16_t)w, row.h};
}

static lv_color_t ink(lv_color_t color)
{
    return dt.old ? style_dim(color, STYLE_BACKGROUND) : color;
}

/* ---- building ---- */

void stocks_detail_shapes(stocks_canvas_t *c)
{
    const layout_rect_t at = grid()->stocks_detail;
    stocks_shape(c, at.x + PAD, at.y + 62, 300, 64);
    stocks_shape(c, at.x + PAD, at.y + 141, at.w - 2 * PAD, HEIGHTS[dt.bar].plot_h + 6);
    for (int i = 0; i < STOCK_SPAN_COUNT; i++) {
        layout_rect_t tile = place_span(i);
        int room = tile.w - 2 * 17;
        stocks_shape(c, tile.x + 17, tile.y + 17, room * 8 / 10, 20);
        stocks_shape(c, tile.x + 17, tile.y + 55, room * 6 / 10, 20);
    }
}

static lv_obj_t *flat(lv_obj_t *parent, int x, int y, int w, int h, lv_color_t color)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_set_clickable(obj, false);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, w, h);
    lv_obj_set_style_bg_color(obj, color, 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(obj, h / 2, 0);
    return obj;
}

static void build_span(lv_obj_t *page, int i)
{
    layout_rect_t at = place_span(i);
    int right = at.x + at.w - TILE_PAD, middle = at.x + at.w / 2;
    lv_obj_t *name;
    if (is_range(i)) {
        name = text_at(page, at.x + TILE_PAD, at.y + RANGE_NAME_Y, LV_TEXT_ALIGN_LEFT, STYLE_LABEL, ink(STYLE_QUIET));
        dt.span[i].track = flat(page, at.x + TILE_PAD, at.y + TRACK_Y, at.w - 2 * TILE_PAD, TRACK_H, ink(STYLE_SWITCH_OFF));
        dt.span[i].knob = flat(page, at.x + TILE_PAD, at.y + TRACK_Y - (KNOB - TRACK_H) / 2, KNOB, KNOB, ink(STYLE_TEXT));
        dt.span[i].low = text_at(page, at.x + TILE_PAD, at.y + RANGE_Y, LV_TEXT_ALIGN_LEFT, STYLE_LABEL, ink(STYLE_TEXT));
        dt.span[i].high = text_at(page, right, at.y + RANGE_Y, LV_TEXT_ALIGN_RIGHT, STYLE_LABEL, ink(STYLE_TEXT));
    } else {
        name = text_at(page, middle, at.y + SPAN_NAME_Y, LV_TEXT_ALIGN_CENTER, STYLE_LABEL, ink(STYLE_QUIET));
        dt.span[i].value = text_at(page, middle, at.y + SPAN_VALUE_Y, LV_TEXT_ALIGN_CENTER, STYLE_LABEL, ink(STYLE_QUIET));
    }
    text_set(name, stock_span_name((stock_span_t)i));
}

static lv_obj_t *words(lv_obj_t *page, int x, int baseline, lv_text_align_t align, style_text_t style, lv_color_t color)
{
    return text_at(page, grid()->stocks_detail.x + x, grid()->stocks_detail.y + baseline, align, style, ink(color));
}

void stocks_detail_build(stocks_canvas_t *c, bool loading, bool old)
{
    constexpr lv_text_align_t LEFT = LV_TEXT_ALIGN_LEFT;
    constexpr lv_text_align_t RIGHT = LV_TEXT_ALIGN_RIGHT;
    dt.bar = c->bar;
    const layout_rect_t at = grid()->stocks_detail;
    const int plot_h = HEIGHTS[dt.bar].plot_h;
    const int right = at.w - PAD;
    lv_obj_t *page = c->page;
    dt.reload.view = (reload_icon_t){};
    dt.loading = loading;
    dt.old = old;
    dt.name_w = 0;
    stocks_block(c, at, BLOCK_NORMAL, GRID_BLOCK_RADIUS, old);
    for (int i = 0; i < STOCK_SPAN_COUNT; i++) {
        stocks_block(c, place_span(i), BLOCK_NORMAL, GRID_TILE_RADIUS, old);
    }
    dt.symbol = words(page, PAD, loading ? NAME_Y + 5 : NAME_Y, LEFT, STYLE_BODY, STYLE_TEXT);
    if (loading) {
        return;
    }
    dt.name = words(page, PAD, NAME_Y, LEFT, STYLE_BODY, STYLE_QUIET);
    dt.session = words(page, right - RELOAD_ROOM, NAME_Y, RIGHT, STYLE_BODY, STYLE_QUIET);
    page_reload_create(&dt.reload, PAGES_FEED_STOCKS, page, at, PAD, RELOAD_TOP, STYLE_TRACK);
    dt.price = words(page, PAD, PRICE_Y, LEFT, STYLE_VALUE, STYLE_TEXT);
    dt.percent = words(page, PAD, PERCENT_Y, LEFT, STYLE_TITLE, STYLE_QUIET);
    dt.money = words(page, PAD, MONEY_Y, LEFT, STYLE_BODY, STYLE_QUIET);
    dt.currency = words(page, PAD, MONEY_Y, LEFT, STYLE_LABEL, STYLE_QUIET);
    dt.close_word = words(page, right, CLOSE_WORD_Y, RIGHT, STYLE_LABEL, STYLE_QUIET);
    dt.close = words(page, right, CLOSE_Y, RIGHT, STYLE_BODY, STYLE_TEXT);
    dt.close_percent = words(page, right, CLOSE_Y, RIGHT, STYLE_LABEL, STYLE_QUIET);
    dt.chart = chart_create(page, at.x + PAD, at.y + PLOT_Y, at.w - 2 * PAD, plot_h, CHART_PRICE);
    dt.note = words(page, at.w / 2, PLOT_Y + plot_h / 2 + 8, LV_TEXT_ALIGN_CENTER, STYLE_BODY, STYLE_QUIET);
    for (int i = 0; i < STOCK_CHART_LABELS; i++) {
        dt.axis[i] = words(page, PAD, HEIGHTS[dt.bar].axis, LEFT, STYLE_LABEL, STYLE_QUIET);
    }
    for (int i = 0; i < STOCK_SPAN_COUNT; i++) {
        build_span(page, i);
    }
}

void stocks_detail_choose(stocks_canvas_t *c, stock_span_t span)
{
    for (int i = 0; i < STOCK_SPAN_COUNT; i++) {
        bool chosen = (int)span == i && !dt.loading;
        c->blocks[1 + i].look = chosen ? BLOCK_CHOSEN : BLOCK_NORMAL;
        if (is_range(i) && !dt.loading) {
            lv_color_t color = ink(chosen ? STYLE_TRACK_CHOSEN : STYLE_SWITCH_OFF);
            if (!lv_color_eq(lv_obj_get_style_bg_color(dt.span[i].track, 0), color)) {
                lv_obj_set_style_bg_color(dt.span[i].track, color, 0);
            }
        }
    }
}

void stocks_detail_step(void)
{
    page_reload_step(&dt.reload);
}

/* ---- filling ---- */

typedef size_t (*format_fn_t)(char *buf, size_t cap, int32_t value);

/* The number, or "--" while it is unknown. Returns how wide it is. */
static int set_number(lv_obj_t *label, style_text_t style, format_fn_t format, opt_i32_t value)
{
    char b[24] = "--";
    if (value.valid) {
        format(b, sizeof b, value.v);
    }
    text_set(label, b);
    return text_width(style, b);
}

/* What stands beside a number of changing width follows it; `x` is from the left end of the block. */
static void move_to(lv_obj_t *label, int x)
{
    x += grid()->stocks_detail.x;
    if (lv_obj_get_style_x(label, 0) != x) {
        lv_obj_set_x(label, x);
    }
}

static void fill_name(const char *symbol, const char *name, const char *session)
{
    int x = PAD + text_width(STYLE_BODY, symbol) + NAME_GAP;
    int end = grid()->stocks_detail.w - PAD - RELOAD_ROOM - text_width(STYLE_BODY, session) - 4 * NAME_GAP;
    text_set(dt.session, session);
    if (dt.name_w != end - x) {
        dt.name_w = end - x;
        text_limit(dt.name, dt.name_w);
    }
    text_set(dt.name, name);
    move_to(dt.name, x);
}

static void fill_numbers(const stock_t *s)
{
    int x = PAD + set_number(dt.price, STYLE_VALUE, stocks_fmt_price, s->price) + CHANGE_GAP;
    move_to(dt.percent, x);
    set_number(dt.percent, STYLE_TITLE, stocks_fmt_pct, s->pct);
    text_set_color(dt.percent, stock_color(s->pct, dt.old));
    move_to(dt.money, x);
    int money = set_number(dt.money, STYLE_BODY, stocks_fmt_change, s->chg);
    text_set_color(dt.money, stock_color(s->chg, dt.old));
    move_to(dt.currency, x + money + WORD_GAP);
    text_set(dt.currency, s->currency);

    text_set(dt.close_word, stock_reference_word(s));
    int percent = set_number(dt.close_percent, STYLE_LABEL, stocks_fmt_pct, s->ref_pct);
    text_set_color(dt.close_percent, stock_color(s->ref_pct, dt.old));
    lv_obj_set_hidden(dt.close_percent, !s->ref_price.valid);   /* one "--" is enough */
    move_to(dt.close, grid()->stocks_detail.w - PAD - (s->ref_price.valid ? percent + WORD_GAP : 0));
    set_number(dt.close, STYLE_BODY, stocks_fmt_price, s->ref_price);
}

static void axis_words(char *buf, size_t cap, const stock_chart_label_t *label, bool use24)
{
    int hour = label->minute / 60, minute = label->minute % 60;
    if (label->minute < 0) {
        snprintf(buf, cap, "%s", label->text);
    } else if (use24) {
        snprintf(buf, cap, "%d:%02d", hour, minute);
    } else {
        char time[8], half[4];
        clockfmt_time(time, sizeof time, half, sizeof half, hour, minute, false);
        snprintf(buf, cap, "%s %s", time, half);
    }
}

static void fill_chart(const stock_t *s, const stock_history_t *history, stock_span_t span, bool extended, bool use24)
{
    stock_chart(s, history, span, extended, &dt.view);
    const stock_chart_t *v = &dt.view;
    const int w = grid()->stocks_detail.w - 2 * PAD;
    for (int i = 0; i < STOCK_CHART_LABELS; i++) {
        char b[16] = "";
        if (i < v->labels) {
            axis_words(b, sizeof b, &v->label[i], use24);
            int wide = text_width(STYLE_LABEL, b);
            int x = (int)lroundf(v->label[i].at * (float)(w - PLOT_DOT)) - wide / 2;
            move_to(dt.axis[i], PAD + LV_CLAMP(0, x, w - wide));   /* in the middle of its place, but not past the ends */
        }
        text_set(dt.axis[i], b);
    }
    text_set(dt.note, v->note != nullptr ? v->note : "");
    lv_obj_set_hidden(dt.chart, v->note != nullptr);
    if (v->note == nullptr) {
        lv_color_t color = v->direction == 0 ? STYLE_QUIET : v->direction < 0 ? STYLE_DOWN : STYLE_UP;
        chart_set(dt.chart, &(chart_data_t){.values = v->values, .count = v->count, .base = v->base, .open = v->open,
                                            .close = v->close, .color = {color, color}, .dim = dt.old});
    }
}

static void fill_range(const stock_t *s, stock_span_t span)
{
    stock_range_t r = stock_range(s, span);
    set_number(dt.span[span].low, STYLE_LABEL, stocks_fmt_price, r.low);
    set_number(dt.span[span].high, STYLE_LABEL, stocks_fmt_price, r.high);
    lv_obj_set_hidden(dt.span[span].knob, r.at < 0);
    layout_rect_t at = place_span(span);
    int x = at.x + TILE_PAD + (int)lroundf(LV_MAX(r.at, 0) * (float)(at.w - 2 * TILE_PAD)) - KNOB / 2;
    if (lv_obj_get_style_x(dt.span[span].knob, 0) != x) {
        lv_obj_set_x(dt.span[span].knob, x);
    }
}

void stocks_detail_refresh(const char *symbol, const stock_t *s, const stock_history_t *history, stock_span_t span, bool extended,
                           bool use24)
{
    text_set(dt.symbol, symbol);
    if (dt.loading) {
        return;
    }
    static stock_t none;   /* a stock without a quote: everything unknown */
    fill_name(symbol, s != nullptr ? s->name : "", s != nullptr ? stocks_session_word(s->session) : "");
    if (s == nullptr) {
        snprintf(none.symbol, sizeof none.symbol, "%s", symbol);
        s = &none;
    }
    fill_numbers(s);
    fill_chart(s, history, span, extended, use24);
    for (int i = 0; i < STOCK_SPAN_COUNT; i++) {
        if (is_range(i)) {
            fill_range(s, (stock_span_t)i);
        } else {
            opt_i32_t change = stock_span_change(s, history, (stock_span_t)i);
            set_number(dt.span[i].value, STYLE_LABEL, stocks_fmt_return, change);
            text_set_color(dt.span[i].value, stock_color(change, dt.old));
        }
    }
}

int stocks_detail_hit(lv_point_t p)
{
    for (int i = 0; i < STOCK_SPAN_COUNT && !dt.loading; i++) {
        if (stocks_hit(place_span(i), p)) {
            return i;
        }
    }
    return -1;
}
