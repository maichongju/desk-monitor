/* UI shell: the swipe pages and what lies over them. That is the title bar, Settings, the pull-down menu, and the covers
 * (Screen off, the bedside clock). It owns the Focus timer, so that it runs whatever page is open. Only the "ui" task may
 * call these (LVGL is single threaded). */
#ifndef SHELL_H
#define SHELL_H

#include "base/store.h"
#include "cover.h"
#include "focus.h"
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

/* A page's edit mode takes the whole bar: its words and clock are hidden and swiping between pages is off. The page adds
 * its own controls to the returned bar (the System page's View switch and Done) and deletes them before it gives the bar
 * back with `on` false. */
lv_obj_t *shell_bar_takeover(bool on);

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

/* Open or close the pull-down menu and the Settings screen without a touch (screenshots and tests). */
void shell_show_menu(bool on);
void shell_show_settings(bool on);
void shell_show_cover(cover_kind_t kind);

#ifdef __cplusplus
}
#endif
#endif
