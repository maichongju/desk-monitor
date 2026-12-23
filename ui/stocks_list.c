/* The right side of the Stocks page: a tile for every stock, and "Add stock" at the next free place. */
#include "stocks_blocks.h"

#include <stdio.h>
#include <string.h>

#include "chart.h"
#include "stock_line.h"
#include "text.h"

/* A stock's tile. */
constexpr int TILE_PAD = 15;
constexpr int SYMBOL_Y = 33;
constexpr int PRICE_UP = 16;         /* the price and the change stand this far above the bottom */
constexpr int LINE_Y = 11;
constexpr int LINE_W = 78;
constexpr int LINE_WIDE_W = 250;     /* in a list of one column */
constexpr int LINE_UNDER = 43;       /* free below the line; it grows with a higher tile */
constexpr int LINE_GAP = 8;          /* a longer symbol takes the place of its line */
constexpr int ONE_COLUMN = 4;        /* up to so many tiles stand below each other */

static struct {
    int  count;
    bool loading, old, bar;
    char symbol[STOCKS_MAX][STOCK_SYMBOL_MAX];
    struct {
        lv_obj_t *price, *percent, *line;   /* `line` is nullptr when the symbol needs its place */
    } tile[STOCKS_MAX];
} sl;

static int tile_count(void)
{
    return sl.count + (sl.count < STOCKS_MAX);
}

/* The tile of stock `i`; the one after the last is "Add stock", across both columns when it starts a row. */
static layout_rect_t place(int i)
{
    int tiles = tile_count();
    const layout_rect_t list = layout_grid(sl.bar)->stocks_list;
    if (tiles <= ONE_COLUMN) {
        return stocks_cell(list, i, tiles, true);
    }
    layout_rect_t row = stocks_cell(list, i / 2, (tiles + 1) / 2, true);
    return i == sl.count && i % 2 == 0 ? row : stocks_cell(row, i % 2, 2, false);
}

static void build_tile(stocks_canvas_t *c, int i)
{
    layout_rect_t at = place(i);
    lv_color_t text = sl.old ? style_dim(STYLE_TEXT, STYLE_BACKGROUND) : STYLE_TEXT;
    int left = at.x + TILE_PAD, right = at.x + at.w - TILE_PAD, bottom = at.y + at.h - PRICE_UP;
    int line_w = at.w == layout_grid(sl.bar)->stocks_list.w ? LINE_WIDE_W : LINE_W;
    text_place(text_create(c->page, STYLE_BODY, text, sl.symbol[i]), left, at.y + SYMBOL_Y, LV_TEXT_ALIGN_LEFT);
    bool room = left + text_width(STYLE_BODY, sl.symbol[i]) + LINE_GAP <= right - line_w;
    if (sl.loading) {
        stocks_shape(c, left, at.y + at.h - 29, 62, 18);
        stocks_shape(c, right - 56, at.y + at.h - 29, 56, 18);
        if (room) {
            stocks_shape(c, right - 70, at.y + LINE_Y, 70, 26);
        }
        return;
    }
    sl.tile[i].price = text_at(c->page, left, bottom, LV_TEXT_ALIGN_LEFT, STYLE_LABEL, text);
    sl.tile[i].percent = text_at(c->page, right, bottom, LV_TEXT_ALIGN_RIGHT, STYLE_LABEL, text);
    sl.tile[i].line = room ? chart_create(c->page, right - line_w, at.y + LINE_Y, line_w, at.h - LINE_Y - LINE_UNDER, CHART_SPARK) : nullptr;
}

void stocks_list_build(stocks_canvas_t *c, const char (*symbols)[STOCK_SYMBOL_MAX], int count, bool loading, bool old)
{
    sl.count = count;
    sl.bar = c->bar;
    sl.loading = loading;
    sl.old = old;
    memcpy(sl.symbol, symbols, sizeof sl.symbol);
    for (int i = 0; i < tile_count(); i++) {   /* all of them before the loading shapes, so that a stock's block has a known number */
        stocks_block(c, place(i), i == count ? BLOCK_ADD : BLOCK_NORMAL, GRID_TILE_RADIUS, old);
    }
    if (count < STOCKS_MAX) {
        stocks_add_words(c->page, place(count), old);
    }
    for (int i = 0; i < count; i++) {
        build_tile(c, i);
    }
}

void stocks_list_choose(stocks_canvas_t *c, const char *symbol)
{
    for (int i = 0; i < sl.count; i++) {
        c->blocks[STOCKS_LIST_FROM + i].look = !sl.loading && strcmp(sl.symbol[i], symbol) == 0 ? BLOCK_CHOSEN : BLOCK_NORMAL;
    }
}

static void refresh_tile(int i, const stock_t *s, bool extended)
{
    char price[16] = "--", percent[16] = "--";
    opt_i32_t change = {};
    if (s != nullptr && s->price.valid) {
        stocks_fmt_price(price, sizeof price, s->price.v);
    }
    if (s != nullptr && s->pct.valid) {
        change = s->pct;
        stocks_fmt_pct(percent, sizeof percent, change.v);
    }
    text_set(sl.tile[i].price, price);
    text_set(sl.tile[i].percent, percent);
    text_set_color(sl.tile[i].percent, stock_color(change, sl.old));
    if (sl.tile[i].line != nullptr) {
        lv_obj_set_hidden(sl.tile[i].line, s == nullptr);
        if (s != nullptr) {
            stock_line_set(sl.tile[i].line, s, extended, sl.old);
        }
    }
}

void stocks_list_refresh(const stocks_rec_t *rec, bool extended)
{
    for (int i = 0; i < sl.count && !sl.loading; i++) {
        refresh_tile(i, stock_view_quote(rec, sl.symbol[i]), extended);
    }
}

int stocks_list_hit(lv_point_t p)
{
    for (int i = 0; i < tile_count(); i++) {
        if (stocks_hit(place(i), p)) {
            return i;
        }
    }
    return -1;
}
