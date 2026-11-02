/* UI shell: top bar, swipe page container, brightness popup and the Settings entry.
 * Pages are placeholders for now. Only the "ui" task may call these (LVGL is single threaded). */
#ifndef SHELL_H
#define SHELL_H

#include "lvgl.h"
#include "settings.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SHELL_PAGE_COUNT 4   /* Home, System, Stocks, Weather */

/* Builds the shell under `parent`. `settings` must outlive the UI; the shell reads it, changes it
 * only through settings_set(), and listens for changes made by anyone else. */
void shell_init(lv_obj_t *parent, settings_t *settings);

/* Local time of day for the top bar. Call when the minute changes, or on any change. */
void shell_set_time(int hour, int minute);

/* Jump to page 0..SHELL_PAGE_COUNT-1 without animation (used by screenshots and tests). */
void shell_show_page(int index);

/* Open or close the brightness popup and the Settings screen (screenshots and tests). */
void shell_show_brightness(bool on);
void shell_show_settings(bool on);

#ifdef __cplusplus
}
#endif
#endif
