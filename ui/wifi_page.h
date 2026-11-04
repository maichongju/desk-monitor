/* The Wi-Fi category of Settings (docs/mockups/settings.html, "Wi-Fi"): a Scan button, the network the device is on
 * (with Disconnect and Forget), then the nearby networks, strongest first, and "Join other" for a hidden one.
 * Tapping a network joins it; one that needs a password opens the password screen (wifi_screen.h). The host
 * calls wifi_poll() a few times a second whether or not this page is showing; the page only draws what the
 * connection reports. Only the "ui" task may call these (LVGL is single threaded). */
#ifndef WIFI_PAGE_H
#define WIFI_PAGE_H

#include "lvgl.h"
#include "wifi.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The connection to show. `wifi` must outlive the UI; nullptr (the default) leaves the category empty. */
void wifi_page_set_wifi(wifi_t *wifi);

/* True when there is a connection to show. */
bool wifi_page_ready(void);

/* Fills `pane` (876 x 392, below the top bar) and starts a scan. The page redraws itself, inside `pane`, when the
 * connection changes, until wifi_page_leave(). */
void wifi_page_build(lv_obj_t *pane);

/* Another category took the pane: stop redrawing. Safe to call when not showing. */
void wifi_page_leave(void);

#ifdef __cplusplus
}
#endif
#endif
