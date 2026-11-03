/* The Settings screen: a category list on the left, the controls of the selected category on the right
 * (docs/mockups/settings.html). Only the "ui" task may call these (LVGL is single threaded). */
#ifndef SETTINGS_PAGE_H
#define SETTINGS_PAGE_H

#include "lvgl.h"
#include "settings.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Builds the screen under `parent`, hidden, below the top bar (the bar is the shell's). It changes
 * settings only through settings_set() and follows changes made by anyone else. `settings` must
 * outlive the UI. Returns the screen's root object. */
lv_obj_t *settings_page_build(lv_obj_t *parent, settings_t *settings);

/* Call each time the screen is shown: back to the first category, any time picker closed. */
void settings_page_open(void);

/* Tells the page what the network-address lookup found ("Toronto, Canada"), or "" / nullptr for nothing
 * yet. Shown under Location when it is Auto. Call from the ui task like the rest. */
void settings_page_set_found(const char *place);

/* Select a category by index (screenshots and tests); out of range is ignored. */
void settings_page_select(int category);

/* Open the time picker on a minutes-after-midnight key such as "home.bed_from" (screenshots and tests). */
void settings_page_open_picker(const char *key);

#ifdef __cplusplus
}
#endif
#endif
