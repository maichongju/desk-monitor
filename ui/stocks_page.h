/* The Stocks page (docs/v2-guide.md, section 7): the chosen stock with its chart and five periods at the left, the list at the
 * right. Holding a stock opens "Edit stocks"; "Add stock" opens the search. Only the "ui" task may call these. */
#ifndef STOCKS_PAGE_H
#define STOCKS_PAGE_H

#include "lvgl.h"
#include "settings.h"
#include "stocks/stock_search.h"
#include "base/store.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Builds the page into `tile`. `settings` must outlive the UI. */
void stocks_page_build(lv_obj_t *tile, settings_t *settings);

/* Redraws what changed; cheap when nothing did. Call about 4 times a second. */
void stocks_page_refresh(const store_t *store, uint32_t now_ms);

/* True while the page shows stale or missing data, for the menu. */
[[nodiscard]] bool stocks_page_attention(void);

/* Called when the selected stock changes (and once for the first one shown), so the data job can fetch what
 * only the shown stock needs, such as its returns. `symbol` is valid during the call only. */
typedef void (*stocks_select_fn_t)(const char *symbol, void *user);
void stocks_page_on_select(stocks_select_fn_t fn, void *user);

/* The symbol search behind "Add stock". Without one, only the popular stocks can be added. It must outlive the UI. */
void stocks_page_set_search(stock_search_t *search);

/* Screenshots and tests: "Edit stocks" open or closed; "Add stock", with `typed` entered and searched for, or nullptr for
 * the popular stocks. */
void stocks_page_edit(bool on);
void stocks_page_open_add(const char *typed);

/* Screenshots and tests: choose a stock of the list. */
void stocks_page_select(int index);

#ifdef __cplusplus
}
#endif
#endif
