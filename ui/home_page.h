/* The Home page (design.md, Home page row; mockup docs/mockups/home.html): the clock, the date, a PC line and the
 * top stocks on the left, the weather on the right, in the Detail or the Simple layout. It reads STORE_TIME,
 * STORE_WEATHER, STORE_STOCKS and STORE_SYS and leaves out whatever has no data. Only the "ui" task may call these. */
#ifndef HOME_PAGE_H
#define HOME_PAGE_H

#include "lvgl.h"
#include "settings.h"
#include "base/store.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Builds the page into `tile` (1280 x 452, the bar sits on top of it). `settings` must outlive the UI. */
void home_page_build(lv_obj_t *tile, settings_t *settings);

/* Redraws what changed; cheap when nothing did. Call about 4 times a second. */
void home_page_refresh(const store_t *store, uint32_t now_ms);

#ifdef __cplusplus
}
#endif
#endif
