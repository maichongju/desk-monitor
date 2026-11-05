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

/* Swipe order, as in design.md section 4. Settings is not a swipe page: the gear opens it. */
typedef enum : uint8_t {
    PAGE_HOME,
    PAGE_SYSTEM,
    PAGE_STOCKS,
    PAGE_WEATHER,
#ifdef DASH_DEV_BUILD
    PAGE_DEV,       /* developer builds only: frame rate, memory, uptime */
#endif
    PAGE_COUNT
} page_id_t;

const char *page_name(page_id_t id);
store_id_t  page_record(page_id_t id);     /* the store record the page shows */

/* Gives the pages what they need beyond the store; call once before page_build(). Both must outlive
 * the UI. */
void pages_init(settings_t *settings);

/* True while any page shows stale or missing data (the top bar puts a coral dot on the gear). */
[[nodiscard]] bool pages_attention(void);

/* Fills `tile` with the page. `store` must outlive the UI. */
void page_build(page_id_t id, lv_obj_t *tile);

/* Redraws what changed on the page; cheap enough to call about 4 times a second. */
void page_refresh(page_id_t id, const store_t *store, uint32_t now_ms);

#ifdef __cplusplus
}
#endif
#endif
