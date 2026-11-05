/* The Developer page: frame rate, worst frame time, free memory and uptime, each with the last minute. Only in a
 * developer build (DASH_DEV_BUILD); it reads STORE_DEV and changes nothing. Only the "ui" task may call these. */
#ifndef DEV_PAGE_H
#define DEV_PAGE_H

#include "lvgl.h"
#include "base/store.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Builds the page into `tile` (1280 x 452, the bar sits on top of it). */
void dev_page_build(lv_obj_t *tile);

/* Redraws when STORE_DEV has a new sample; cheap otherwise. Call about 4 times a second. */
void dev_page_refresh(const store_t *store, uint32_t now_ms);

#ifdef __cplusplus
}
#endif
#endif
