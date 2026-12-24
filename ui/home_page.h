/* The Home page (docs/v2-guide.md, section 7): a block with the clock and the weather at the left, two rows at the right.
 * core/home_rows.h decides what the rows hold. Only the "ui" task may call these (LVGL is single threaded). */
#ifndef HOME_PAGE_H
#define HOME_PAGE_H

#include "base/store.h"
#include "home_rows.h"
#include "lvgl.h"
#include "settings.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Builds the page into `tile`. `settings` must outlive the UI; the page only reads it. */
void home_page_build(lv_obj_t *tile, settings_t *settings);

/* Shows the records; call about 4 times a second. Only what differs is drawn again, and nothing but the clock while the
 * page is not on screen. */
void home_page_refresh(const store_t *store, uint32_t now_ms);

/* What Home remembers, such as the failed print that was tapped away. */
const home_memory_t *home_page_memory(void);

#ifdef __cplusplus
}
#endif
#endif
