/* The Flights page (docs/v2-guide.md, section 7): the planes around home on a radar, the chosen one in a block of its own, and
 * the list. Read from STORE_FLIGHTS. The radar is in flights_radar.c, the list in flights_list.c. Only the "ui" task may
 * call these. */
#ifndef FLIGHTS_PAGE_H
#define FLIGHTS_PAGE_H

#include "lvgl.h"
#include "settings.h"
#include "base/store.h"

#ifdef __cplusplus
extern "C" {
#endif

void flights_page_build(lv_obj_t *tile, settings_t *settings);

/* Redraws what changed; cheap when nothing did. Call about 4 times a second. */
void flights_page_refresh(const store_t *store, uint32_t now_ms);

/* True while the page shows old data or none. */
[[nodiscard]] bool flights_page_attention(void);

/* Choose a plane by its callsign, as a tap would; it may come into range later. "" follows the closest one again. For
 * screenshots and tests. */
void flights_page_select(const char *callsign);

#ifdef __cplusplus
}
#endif
#endif
