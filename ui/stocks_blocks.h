/* The pieces of the Stocks page: the page itself, "Edit stocks" and "Add stock". They share one block page and take turns on
 * it. stocks_page.c decides whose turn it is and passes the touches on; only these files use this. */
#ifndef STOCKS_BLOCKS_H
#define STOCKS_BLOCKS_H

#include "block.h"
#include "settings.h"
#include "stocks/stock_search.h"
#include "stocks/stock_view.h"
#include "style.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    settings_t *settings;
    lv_obj_t   *page;
    block_t     blocks[BLOCK_MAX];
    int         count;
    bool        bar;      /* the title bar stands over the page (layout.h); the screens over it always have it */
} stocks_canvas_t;

/* ---- helpers, in stocks_page.c ---- */

void stocks_clear(stocks_canvas_t *c);   /* takes everything off the page */
void stocks_block(stocks_canvas_t *c, layout_rect_t at, block_look_t look, int radius, bool dim);
void stocks_shape(stocks_canvas_t *c, int x, int y, int w, int h);
void stocks_show_blocks(stocks_canvas_t *c);
bool stocks_hit(layout_rect_t at, lv_point_t p);

/* Cell `i` of `n` that share `room`, side by side or one below the other. The fractions of a pixel are spread out. */
layout_rect_t stocks_cell(layout_rect_t room, int i, int n, bool downwards);

/* "+ Add stock" in the middle of a dashed tile; the rectangle is relative to `parent`. */
void stocks_add_words(lv_obj_t *parent, layout_rect_t at, bool old);

bool stocks_on_list(const settings_t *settings, const char *symbol);

/* ---- the chosen stock and the five periods, in stocks_detail.c ---- */

/* The blocks of the page in this order: the chosen stock, the periods, the list, the loading shapes. */
constexpr int STOCKS_LIST_FROM = 1 + STOCK_SPAN_COUNT;

void stocks_detail_build(stocks_canvas_t *c, bool loading, bool old);
void stocks_detail_shapes(stocks_canvas_t *c);                         /* while loading */
void stocks_detail_choose(stocks_canvas_t *c, stock_span_t span);   /* the looks of the tiles; stocks_show_blocks() follows */

/* The refresh icon's look, on every refresh of the page while the page itself is shown (not loading, not a message). */
void stocks_detail_step(void);

/* `s` is nullptr while the stock has no quote. */
void stocks_detail_refresh(const char *symbol, const stock_t *s, const stock_history_t *history, stock_span_t span, bool extended,
                           bool use24);
int  stocks_detail_hit(lv_point_t p);   /* a stock_span_t, or -1 */

/* ---- the list, in stocks_list.c ---- */

void stocks_list_build(stocks_canvas_t *c, const char (*symbols)[STOCK_SYMBOL_MAX], int count, bool loading, bool old);
void stocks_list_choose(stocks_canvas_t *c, const char *symbol);
void stocks_list_refresh(const stocks_rec_t *rec, bool extended);
int  stocks_list_hit(lv_point_t p);   /* a stock, the number of stocks for "Add stock", or -1 */

/* ---- "Edit stocks", in stock_edit_screen.c ---- */

void stock_edit_screen_begin(stocks_canvas_t *c);   /* reads the saved list; the removed rows of last time are gone */
void stock_edit_screen_show(const stocks_rec_t *rec);
void stock_edit_screen_refresh(const stocks_rec_t *rec);
bool stock_edit_screen_add_hit(lv_point_t p);       /* the "Add stock" tile */
void stock_edit_screen_add(const char *symbol, const char *name);

/* ---- "Add stock", in stock_add_screen.c ---- */

/* Runs when a stock is chosen. */
typedef void (*stock_add_fn_t)(const char *symbol, const char *name);

/* Without a search only the popular stocks can be added. It must outlive the UI. */
void stock_add_screen_set_search(stock_search_t *search);

/* Opens on the popular stocks, or with the keyboard and `typed` searched for. */
void stock_add_screen_open(stocks_canvas_t *c, const char *typed, stock_add_fn_t added);
void stock_add_screen_close(void);
bool stock_add_screen_back(void);   /* false when there was no keyboard to leave: the screen itself is to be left */
void stock_add_screen_clicked(lv_point_t p);

#ifdef __cplusplus
}
#endif
#endif
