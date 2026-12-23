/* UI shell: the swipe pages and what lies over them. That is the title bar, Settings, the pull-down menu, and the covers
 * (Screen off, the bedside clock). It owns the Focus timer, so that it runs whatever page is open. Only the "ui" task may
 * call these (LVGL is single threaded). */
#ifndef SHELL_H
#define SHELL_H

#include "base/store.h"
#include "cover.h"
#include "focus.h"
#include "hal.h"
#include "lvgl.h"
#include "settings.h"
#include "wifi.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Builds the shell under `parent`. `settings` and `store` must outlive the UI; the shell reads
 * settings, changes them only through settings_set(), and listens for changes made by anyone else.
 * It only reads the store. */
void shell_init(lv_obj_t *parent, settings_t *settings, const store_t *store);

/* The backlight of a platform that has one; without this the shell dims by drawing over the screen. Call after
 * shell_init(). `light` must outlive the UI. */
void shell_set_backlight(const hal_backlight_t *light);

/* A platform that changes page by sliding finished pictures (hal.h); without this LVGL draws every step. Call after
 * shell_init(). Both must outlive the UI. */
void shell_set_slide(const hal_slide_t *slide, const store_t *store);

/* Call after every lv_timer_handler(): moves a slide along, and keeps the pictures of the pages next to the one on
 * screen ready. Does nothing without shell_set_slide(). */
void shell_frame(void);

/* The connection, to tell a lost Wi-Fi from old data. `wifi` must outlive the UI; without one it never counts as lost. */
void shell_set_wifi(const wifi_t *wifi);

/* Refresh in the menu: the host fetches again now. */
void shell_on_refresh(void (*refresh)(void *user), void *user);

/* Call about 4 times a second: the clock (from STORE_TIME), the Focus timer and each page's state. */
void shell_tick(uint32_t now_ms);

/* Index of the page on screen (0 to the last swipe page, see pages.h). */
int shell_page(void);

/* Jump to a swipe page (0 to the last, see pages.h) without animation. Leaves Settings. */
void shell_show_page(int index);

/* ---- for the pages ---- */

/* The Focus timer: Home shows it and dismisses "Time is up". */
focus_t *shell_focus(void);

/* The Wi-Fi has been away for a few seconds. */
bool shell_wifi_lost(void);

/* A full-screen sub-page of a page (the Add stock screen) takes over the bar: `title` replaces the page name and swiping
 * between pages is off. `back` runs when the arrow is tapped. Passing a nullptr `back` hands the bar back. */
typedef void (*shell_back_fn_t)(void);
void shell_bar_subpage(const char *title, shell_back_fn_t back);

/* The same for a smaller screen of Settings: its title, a quiet note in the centre (nullptr for none) and what the arrow
 * runs. A nullptr `back` gives the bar back to Settings. The strings must outlive the screen. */
void shell_bar_settings(const char *title, const char *note, shell_back_fn_t back);

/* A short note in the centre of the bar for the sub-page that has it ("The first four show on Home"). It goes with the
 * sub-page; `text` must outlive it. */
void shell_bar_subpage_note(const char *text);

/* The name in the bar while swipe page `page` is on screen, in place of its own ("Toronto" for Weather). Empty gives the
 * page's own name back. Cheap to call every tick. */
void shell_bar_name(int page, const char *name);

/* A short note in the centre of the bar (the Flights page's "11 in range"). It shows only while swipe page `page` is on
 * screen and the bar is in its normal mode; `warn` marks it as old data. An empty `text` clears it. Cheap to call every
 * tick: nothing is redrawn when nothing changed. */
void shell_bar_note(int page, const char *text, bool warn);

/* The same place for something wrong with the thing the page is about (the Printer page's warnings), with a warning sign;
 * `notice` is quiet, else it is orange. `on_tap` runs when it is tapped. A note of the page takes its place. Empty clears it. */
void shell_bar_alert(int page, const char *text, bool notice, void (*on_tap)(void));

/* Open or close the pull-down menu, the all-pages screen and the Settings screen without a touch (screenshots and tests).
 * The all-pages screen does not open over Settings, a sub-page, the menu or a cover. */
void shell_show_menu(bool on);

/* Whether the page stands under the title bar now: always with the "Top bar" switch on, else only while it has a warning
 * in it (top_bar.h). Never Home. A page lays out its blocks by this and builds them again when it changes. */
bool shell_bar_on(int page);

/* A screen of the page that cannot do without its name in the bar, such as "Choose your printer". */
void shell_bar_force(int page, bool on);
void shell_show_all_pages(bool on);
void shell_show_settings(bool on);
void shell_show_cover(cover_kind_t kind);

#ifdef __cplusplus
}
#endif
#endif
