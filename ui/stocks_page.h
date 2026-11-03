/* The Stocks page (design.md "Detail layout", mockup docs/mockups/stocks.html): the watchlist on the
 * left, the selected stock on the right, all read from STORE_STOCKS. Only the "ui" task may call these. */
#ifndef STOCKS_PAGE_H
#define STOCKS_PAGE_H

#include "lvgl.h"
#include "settings.h"
#include "store.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Builds the page into `tile` (1280 x 452, the bar sits on top of it). `settings` must outlive the UI. */
void stocks_page_build(lv_obj_t *tile, settings_t *settings);

/* Redraws what changed; cheap when nothing did. Call about 4 times a second. */
void stocks_page_refresh(const store_t *store, uint32_t now_ms);

/* True while the page shows stale or missing data, so the top bar can put its coral dot on the gear. */
[[nodiscard]] bool stocks_page_attention(void);

/* Called when the selected stock changes (and once for the first one shown), so the data job can fetch what
 * only the shown stock needs, such as its returns. `symbol` is valid during the call only. */
typedef void (*stocks_select_fn_t)(const char *symbol, void *user);
void stocks_page_on_select(stocks_select_fn_t fn, void *user);

/* Screenshots and tests: select a row of the watchlist. */
void stocks_page_select(int index);

#ifdef __cplusplus
}
#endif
#endif
