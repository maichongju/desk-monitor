/* The city search screen of Settings > Time & place (docs/mockups/settings.html, "City search"): a text
 * field, up to three match chips and an on-screen keyboard. Typing then the check key asks the service
 * (city_search.h, off the UI task); tapping a chip saves that place, switches Location to Manual and
 * closes the screen. Only the "ui" task may call these (LVGL is single threaded). */
#ifndef CITY_SCREEN_H
#define CITY_SCREEN_H

#include "place/city_search.h"
#include "lvgl.h"
#include "settings.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Called with true when the screen opens and false when it closes, so the page behind it can step aside. */
typedef void (*city_screen_visibility_t)(bool open);

/* Builds the screen, hidden, over the whole Settings area under `parent` (below the top bar). `settings`
 * must outlive the UI. */
void city_screen_build(lv_obj_t *parent, settings_t *settings, city_screen_visibility_t on_visibility);

/* Opens with an empty field. `search` must outlive the screen. */
void city_screen_open(city_search_t *search);

/* Opens with `text` typed and its search already started (screenshots and tests). */
void city_screen_open_with(city_search_t *search, const char *text);

/* Closes without picking: a running search is dropped. Safe to call when closed. */
void city_screen_close(void);

bool city_screen_is_open(void);

#ifdef __cplusplus
}
#endif
#endif
