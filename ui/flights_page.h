/* The Flights page (docs/mockups/flights.html): a radar of the aircraft around home on the left, and on the right
 * either the list of planes by distance or the card of the selected one. Read from STORE_FLIGHTS. Only the "ui"
 * task may call these. */
#ifndef FLIGHTS_PAGE_H
#define FLIGHTS_PAGE_H

#include "lvgl.h"
#include "settings.h"
#include "base/store.h"
#include "flights/flights_map.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Builds the page into `tile` (1280 x 452, the bar sits on top of it). */
void flights_page_build(lv_obj_t *tile, settings_t *settings);

/* The map under the radar: the page shows `image` (FMAP_IMAGE_PX RGB565 pixels, written by the map job) whenever
 * flights_map_current() says it is of the place and radius on the radar, and the "(c) OpenStreetMap" credit with it.
 * Without a map the radar is rings on the page's dark. Call once, after the build. */
void flights_page_set_map(flights_map_t *map, const uint16_t *image);

/* Redraws what changed; cheap when nothing did. Call about 4 times a second. */
void flights_page_refresh(const store_t *store, uint32_t now_ms);

/* True while the page shows stale or missing data, so the top bar can put its coral dot on the gear. */
[[nodiscard]] bool flights_page_attention(void);

/* Select a plane by callsign (a tap on its row or on the radar does the same) and open its card. An empty or
 * unknown callsign closes the card. Used by screenshots and tests. */
void flights_page_select(const char *callsign);

#ifdef __cplusplus
}
#endif
#endif
