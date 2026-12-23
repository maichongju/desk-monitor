/* The Settings page (docs/v2-guide.md, section 7): the categories at the left, the rows of the chosen one at the right, and
 * the smaller screens that open from them. Only the "ui" task may call these (LVGL is single threaded). */
#ifndef SETTINGS_PAGE_H
#define SETTINGS_PAGE_H

#include "base/store.h"
#include "logsave.h"
#include "lvgl.h"
#include "manual_clock.h"
#include "place/city_search.h"
#include "printer/printer_link.h"
#include "printer/printer_setup.h"
#include "settings.h"
#include "system/pairing.h"
#include "system/pclink.h"
#include "wifi.h"

#ifdef __cplusplus
extern "C" {
#endif

/* In the order they are listed. */
typedef enum : uint8_t {
    SETTINGS_WIFI,
    SETTINGS_DISPLAY,
    SETTINGS_TIME,
    SETTINGS_UNITS,
    SETTINGS_HOME,
    SETTINGS_STOCKS,
    SETTINGS_FLIGHTS,
    SETTINGS_PAGES,
    SETTINGS_PC,
    SETTINGS_PRINTER,
    SETTINGS_ABOUT,
    SETTINGS_DEVELOPER,
    SETTINGS_CATEGORY_COUNT
} settings_category_t;

/* Builds the page under `parent`, hidden and empty. It changes settings only through settings_set() and follows changes made
 * by anyone else. `settings` must outlive the UI. Returns the page. */
lv_obj_t *settings_page_build(lv_obj_t *parent, settings_t *settings);

/* Each time it comes on screen: opens on Wi-Fi. And when it goes: a smaller screen closes, typed text is forgotten, and
 * nothing is left that could redraw. */
void settings_page_open(void);
void settings_page_close(void);

/* A code with a countdown is out (pairing a PC, setting up the printer): the screen stays on. */
bool settings_page_code_shown(void);

/* What the categories need beyond the settings. Each must outlive the UI; without it (nullptr, the default) its rows are
 * left out. The host calls wifi_poll() itself. */
void settings_page_set_search(city_search_t *search);
void settings_page_set_manual_clock(manual_clock_t *clock);
void settings_page_set_wifi(wifi_t *wifi);
void settings_page_set_pairing(pairing_t *pairing, const pclink_t *link);
/* Where the agent finds this device, for the command the pairing screen shows: an address or a host name. Without one
 * (nullptr or "", the simulator) the command has none. */
void settings_page_set_agent_host(const char *host);

/* The saved log, for the Developer rows and the card in About. */
void settings_page_set_log(logsave_t *log);

/* `store` has the state of the printer link. The setup itself is the screen of printer_blocks.h, given to it with
 * printer_page_set_setup(). */
void settings_page_set_printer(printer_setup_t *setup, const store_t *store);

/* ---- without a touch, for screenshots and tests ---- */

void settings_page_select(int category);            /* a settings_category_t; out of range is ignored */
void settings_page_open_city(const char *typed);    /* searches for it at once; "" only opens the screen */
void settings_page_open_wifi(const char *ssid);     /* the password of a listed network; nullptr: a network that hides its name */
void settings_page_open_hours(const char *key);     /* the two times that "disp.off_from" or "home.bed_from" begins */
void settings_page_open_set_time(void);

#ifdef __cplusplus
}
#endif
#endif
