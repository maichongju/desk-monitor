/* The Weather page (docs/v2-guide.md): the weather now, a chart of 24 hours, five days that switch the chart, and the wind,
 * the sun and the air. Reads STORE_WEATHER. Only the "ui" task may call these. */
#ifndef WEATHER_PAGE_H
#define WEATHER_PAGE_H

#include "base/store.h"
#include "lvgl.h"
#include "settings.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Builds the page into `tile` (the whole screen, the title bar lies over it). `settings` must outlive the UI. */
void weather_page_build(lv_obj_t *tile, settings_t *settings);

/* Redraws what changed; cheap when nothing did. Call about 4 times a second. */
void weather_page_refresh(const store_t *store, uint32_t now_ms);

/* True while the page shows old data or none, for the warning dot of the menu. */
[[nodiscard]] bool weather_page_attention(void);

#ifdef __cplusplus
}
#endif
#endif
