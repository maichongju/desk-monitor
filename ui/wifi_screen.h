/* The Wi-Fi password screen of Settings > Wi-Fi (docs/mockups/settings.html, "Password entry" and "Join other"): a
 * full-screen keyboard with the password field, or with a network-name and a password field for a hidden network.
 * The check key joins; the screen closes itself when the radio reports the join, and says what went wrong when
 * it did not. Only the "ui" task may call these (LVGL is single threaded). */
#ifndef WIFI_SCREEN_H
#define WIFI_SCREEN_H

#include "lvgl.h"
#include "wifi.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Called with true when the screen opens and false when it closes, so the page behind it can step aside. */
typedef void (*wifi_screen_visibility_t)(bool open);

/* Builds the screen, hidden, over the whole Settings area under `parent` (below the top bar). */
void wifi_screen_build(lv_obj_t *parent, wifi_t *wifi, wifi_screen_visibility_t on_visibility);

/* Without a connection the screen cannot open. `wifi` must outlive the UI; nullptr switches it off. */
void wifi_screen_set_wifi(wifi_t *wifi);

/* Opens for a listed network that needs a password. */
void wifi_screen_open(const char *ssid);

/* Opens for a hidden network: a name field and a password field. */
void wifi_screen_open_other(void);

/* Closes; a join that has started carries on. Safe to call when closed. */
void wifi_screen_close(void);

bool wifi_screen_is_open(void);

#ifdef __cplusplus
}
#endif
#endif
