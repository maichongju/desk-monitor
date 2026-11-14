/* UI shell: top bar, swipe page container, the pull-down shade (brightness and the gear) and the Settings entry.
 * The pages are stubs for now (pages.h). Only the "ui" task may call these (LVGL is single threaded). */
#ifndef SHELL_H
#define SHELL_H

#include "lvgl.h"
#include "settings.h"
#include "base/store.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Builds the shell under `parent`. `settings` and `store` must outlive the UI; the shell reads
 * settings, changes them only through settings_set(), and listens for changes made by anyone else.
 * It only reads the store. */
void shell_init(lv_obj_t *parent, settings_t *settings, const store_t *store);

/* Call about 4 times a second: updates the top bar clock (from STORE_TIME) and each page's state. */
void shell_tick(uint32_t now_ms);

/* Index of the page on screen (0 to the last swipe page, see pages.h). */
int shell_page(void);

/* Jump to a swipe page (0 to the last, see pages.h) without animation (used by screenshots and tests). */
void shell_show_page(int index);

/* A full-screen sub-page of a page (the Add stock screen) takes over the bar: the back arrow and `title` replace the
 * page dots, and swiping between pages is off. `back` runs when the arrow is tapped. Passing a
 * nullptr `back` hands the bar back. */
typedef void (*shell_back_fn_t)(void);
void shell_bar_subpage(const char *title, shell_back_fn_t back);

/* A page's edit mode takes the left and right of the bar: the page dots are hidden and swiping
 * between pages is off. The page adds its own controls to the returned bar (the System page's View switch and Done) and
 * deletes them before it gives the bar back with `on` false. The clock stays. */
lv_obj_t *shell_bar_takeover(bool on);

/* A short note in the bar, right of the page dots (the Flights page's "11 in range"). It shows only while swipe page
 * `page` is on screen and the bar is in its normal mode; `warn` draws it in the amber of a stale page. An empty
 * `text` clears it. Cheap to call every tick: nothing is redrawn when nothing changed. */
void shell_bar_note(int page, const char *text, bool warn);

/* Open or close the pull-down shade and the Settings screen without animation (screenshots and tests). */
void shell_show_shade(bool on);
void shell_show_settings(bool on);

#ifdef __cplusplus
}
#endif
#endif
