/* The Weather page (design.md "Weather page layout", mockup docs/mockups/weather.html): the fixed top
 * zone and the right side read from STORE_WEATHER; the editable zone is a grid of blocks with an
 * on-device slot picker (long press to edit). Only the "ui" task may call these. */
#ifndef WEATHER_PAGE_H
#define WEATHER_PAGE_H

#include "lvgl.h"
#include "settings.h"
#include "base/store.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Builds the page into `tile` (1280 x 412). `settings` and `store` must outlive the UI. */
void weather_page_build(lv_obj_t *tile, settings_t *settings);

/* Redraws what changed; cheap when nothing did. Call about 4 times a second. */
void weather_page_refresh(const store_t *store, uint32_t now_ms);

/* True while the page shows stale or missing data, so the top bar can put its coral dot on the gear. */
[[nodiscard]] bool weather_page_attention(void);

/* Screenshots and tests: enter or leave edit mode, and select a slot in it. */
void weather_page_edit(bool on, int row, int col);

#ifdef __cplusplus
}
#endif
#endif
