/* The Add stock screen of the Stocks page (docs/mockups/stocks.html, G3 and G4): a search field, twelve popular
 * tickers and, once the field is tapped, an on-screen keyboard with up to four matches above it. Typing asks
 * the provider's symbol search (stock_search.h, off the UI task); tapping a match, a popular ticker, or the
 * check key on an exact ticker adds it through settings_set_watchlist() and closes the screen. Only the "ui"
 * task may call these (LVGL is single threaded). */
#ifndef STOCK_ADD_SCREEN_H
#define STOCK_ADD_SCREEN_H

#include "lvgl.h"
#include "settings.h"
#include "stocks/stock_search.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Called with the symbol that was just added. */
typedef void (*stock_add_done_fn_t)(const char *symbol);

/* Called with true when the screen opens and false when it closes, so the page can take the top bar's back
 * arrow and title while it is open. */
typedef void (*stock_add_visibility_fn_t)(bool open);

/* Builds the screen, hidden, over the whole 1280 x 452 page under `parent` (the top bar is the shell's and
 * sits above it). Returns its root so the page can give it its background. `settings` must outlive the UI. */
lv_obj_t *stock_add_screen_build(lv_obj_t *parent, settings_t *settings, stock_add_done_fn_t done,
                                 stock_add_visibility_fn_t visibility);

/* The search to use; without one, only the popular tickers and exact tickers (nothing is checked) work. It
 * must outlive the UI. */
void stock_add_screen_set_search(stock_search_t *search);

/* Opens on the popular tickers. */
void stock_add_screen_open(void);

/* Opens with the keyboard up and `typed` entered, its search started (screenshots and tests). */
void stock_add_screen_open_with(const char *typed);

/* The top bar's back arrow: leaves the keyboard, then the screen. */
void stock_add_screen_back(void);

void stock_add_screen_close(void);
bool stock_add_screen_is_open(void);

#ifdef __cplusplus
}
#endif
#endif
