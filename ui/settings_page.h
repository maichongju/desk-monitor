/* The Settings screen: a category list on the left, the controls of the selected category on the right
 * (docs/mockups/settings.html). Only the "ui" task may call these (LVGL is single threaded). */
#ifndef SETTINGS_PAGE_H
#define SETTINGS_PAGE_H

#include "manual_clock.h"
#include "place/city_search.h"
#include "lvgl.h"
#include "settings.h"
#include "base/store.h"
#include "printer/printer_link.h"
#include "printer/printer_setup.h"
#include "system/pairing.h"
#include "system/pclink.h"
#include "wifi.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Builds the screen under `parent`, hidden, below the top bar (the bar is the shell's). It changes
 * settings only through settings_set() and follows changes made by anyone else. `settings` must
 * outlive the UI. Returns the screen's root object. */
lv_obj_t *settings_page_build(lv_obj_t *parent, settings_t *settings);

/* Call each time the screen is shown: back to the first category (Wi-Fi), any picker or Set time screen closed. */
void settings_page_open(void);

/* Gives the page a way to search for a city. With it, Location Manual shows a City row that opens the search
 * screen; without it (nullptr, the default) Manual has no City row. `search` must outlive the UI. */
void settings_page_set_search(city_search_t *search);

/* Opens the city search with `typed` entered and its search started (screenshots and tests). Needs a search
 * from settings_page_set_search(). */
void settings_page_open_city(const char *typed);

/* Gives Time & place its manual clock (core/manual_clock.h). With it, Clock Manual shows a Set time row that opens the
 * five-drum screen and starts the clock; without it (nullptr, the default) the row is greyed. `clock` must outlive the UI. */
void settings_page_set_manual_clock(manual_clock_t *clock);

/* Opens the Set time screen (screenshots and tests). Needs a clock from settings_page_set_manual_clock(). */
void settings_page_open_set_time(void);

/* Gives the Wi-Fi category its connection (core/wifi.h). Without it (nullptr, the default) the category stays empty.
 * The host calls wifi_poll() itself. `wifi` must outlive the UI. */
void settings_page_set_wifi(wifi_t *wifi);

/* Gives the PC category its pairing (core/system/pairing.h) and, optionally, the link to show "Connected" from. Without a
 * pairing (nullptr, the default) the category stays empty. Both must outlive the UI. */
void settings_page_set_pairing(pairing_t *pairing, const pclink_t *link);

/* Gives the Printer category its setup (core/printer/printer_setup.h) and the address of the setup page as a phone reaches it.
 * Without a setup (nullptr, the default) the category stays empty. `setup` must outlive the UI; `url` is copied. */
void settings_page_set_printer_setup(printer_setup_t *setup, const char *url);

/* The printer link behind the Printer category: its state and the printers found are read from `store`. */
void settings_page_set_printer_link(const store_t *store, printer_link_t *link);

/* Opens the Wi-Fi password screen for the listed network `ssid`, or the hidden-network screen when `ssid` is nullptr
 * or empty (screenshots and tests). Needs a connection from settings_page_set_wifi(). */
void settings_page_open_wifi(const char *ssid);

/* Select a category by index (screenshots and tests); out of range is ignored. */
void settings_page_select(int category);

/* Open the time picker on a minutes-after-midnight key such as "home.bed_from" (screenshots and tests). */
void settings_page_open_picker(const char *key);

#ifdef __cplusplus
}
#endif
#endif
