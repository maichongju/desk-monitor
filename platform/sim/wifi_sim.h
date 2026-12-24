/* Simulator Wi-Fi: a fake radio with a fixed list of networks, so the Settings Wi-Fi page can be tried on a PC.
 * A scan takes 1.5 s and a join 1.2 s. A secured network accepts any password of 8 to 63 characters (the
 * WPA2 rule) except "wrongpass", and refuses a shorter one; a name that is not in the list is accepted only as the hidden
 * network "MyHiddenNet". Starts connected to "Home-WiFi" unless told otherwise. */
#ifndef WIFI_SIM_H
#define WIFI_SIM_H

#include "hal.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HAL_SIM_WIFI_SCAN_MS 1500u
#define HAL_SIM_WIFI_JOIN_MS 1200u

/* From now on a scan finds no network. */
void hal_sim_wifi_empty(void);

/* The one fake radio. `connected` chooses the starting state; `clock` times the scan and the join. */
const hal_wifi_t *hal_sim_wifi(const hal_clock_t *clock, bool connected);

#ifdef __cplusplus
}
#endif
#endif
