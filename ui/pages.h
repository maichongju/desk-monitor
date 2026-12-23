/* The swipe pages: build each into its tile once, then refresh it from the store about 4 times a second.
 * Only the "ui" task may call these (LVGL is single threaded). */
#ifndef PAGES_H
#define PAGES_H

#include "lvgl.h"
#include "settings.h"
#include "base/store.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The swipe pages. The user sets their order in Settings (pg.order). Settings is not a swipe page. */
typedef enum : uint8_t {
    PAGE_HOME,
    PAGE_SYSTEM,
    PAGE_STOCKS,
    PAGE_WEATHER,
    PAGE_FLIGHTS,
    PAGE_PRINTER,
    PAGE_USAGE,
    PAGE_COUNT
} page_id_t;

const char *page_name(page_id_t id);
page_id_t   page_of_setting(settings_page_t page);   /* the swipe page of a row of Settings, Pages */
store_id_t  page_record(page_id_t id);     /* the store record the page shows */

/* Gives the pages what they need beyond the store; call once before page_build(). Both must outlive
 * the UI. */
void pages_init(settings_t *settings);

/* The data whose fetch jobs are paused while no page on screen needs it. */
typedef enum : uint8_t { PAGES_FEED_WEATHER, PAGES_FEED_STOCKS, PAGES_FEED_FLIGHTS, PAGES_FEED_COUNT } pages_feed_t;

/* Call whenever the jobs of a feed are paused or resumed; a feed starts as paused. */
void pages_set_fetching(pages_feed_t feed, bool fetching, uint32_t now_ms);

/* True while any page has something to warn about (the top bar puts a coral dot on the gear): stale or missing
 * data that is being fetched, or the printer's. */
[[nodiscard]] bool pages_attention(uint32_t now_ms);

/* Puts the tiles side by side in the owner's order (Home first) and gives each the swipes that lead from it. A hidden page
 * stands apart behind them, where no swipe leads; a block on Home can still open it. */
void pages_arrange(lv_obj_t *const tiles[PAGE_COUNT], lv_dir_t swipes[PAGE_COUNT]);

/* Fills `tile` with the page. `store` must outlive the UI. */
void page_build(page_id_t id, lv_obj_t *tile);

/* Redraws what changed on the page; cheap enough to call about 4 times a second. */
void page_refresh(page_id_t id, const store_t *store, uint32_t now_ms);

#ifdef __cplusplus
}
#endif
#endif
