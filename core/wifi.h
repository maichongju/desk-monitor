/* The Wi-Fi connection as the UI and the net task see it (docs/design.md, Settings > Wi-Fi). It wraps the radio
 * of platform/hal.h: keeps the list of nearby networks tidy (one row per name, strongest first), remembers the
 * network and password the user joined, and lets the UI poll for changes by revision number. Nothing here
 * blocks. One task calls it (the UI task on the board and in the simulator). Pure C, no LVGL. */
#ifndef WIFI_H
#define WIFI_H

#include <stddef.h>
#include <stdint.h>

#include "hal.h"

#ifdef __cplusplus
extern "C" {
#endif

#define WIFI_KEY_SSID "wifi.ssid"   /* the saved network; the password sits beside it in plain text (NVS) */
#define WIFI_KEY_PASS "wifi.pass"

typedef struct {
    const hal_wifi_t  *radio;
    const hal_kv_t    *kv;
    hal_wifi_ap_t      nearby[HAL_WIFI_SCAN_MAX];
    size_t             count;
    bool               scanning, scanned;
    hal_wifi_status_t  st;
    char               pending_ssid[HAL_WIFI_SSID_MAX + 1];   /* a join that is saved once it succeeds */
    char               pending_pass[HAL_WIFI_PASS_MAX + 1];
    uint32_t           revision;
} wifi_t;

/* `radio` and `kv` must outlive `w`. `kv` may be nullptr: nothing is then remembered. */
void wifi_init(wifi_t *w, const hal_wifi_t *radio, const hal_kv_t *kv);

/* Joins the saved network, if there is one and the radio is not already connected. True when a join started. */
bool wifi_restore(wifi_t *w);

/* Starts a scan. False when one is running. The old list stays until the new one arrives. */
bool wifi_scan(wifi_t *w);

/* Call a few times a second: collects a finished scan and follows the connection. A successful join is saved
 * here. Bumps the revision when anything the UI shows changed. */
void wifi_poll(wifi_t *w);

/* Joins `ssid`; "" or nullptr for `password` means an open network. False for an empty or too long name or
 * password. */
bool wifi_join(wifi_t *w, const char *ssid, const char *password);

/* Joins `ssid` with the password saved for it. False when it is not the saved network. */
bool wifi_join_saved(wifi_t *w, const char *ssid);

bool wifi_is_saved(const wifi_t *w, const char *ssid);

void wifi_disconnect(wifi_t *w);

/* Disconnects and erases the saved network and password. */
void wifi_forget(wifi_t *w);

/* A UI that is still drawing the revision it last saw has nothing new to draw. */
static inline uint32_t wifi_revision(const wifi_t *w) { return w->revision; }

/* 1 to 4 bars for a signal in dBm. */
int wifi_bars(int8_t rssi);

/* "2.4 GHz" or "5 GHz" for a channel number. */
const char *wifi_band(uint8_t channel);

#ifdef __cplusplus
}
#endif
#endif
