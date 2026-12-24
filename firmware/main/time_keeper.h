/* The time on the board. Set by hand or from the network, it is kept in the chip's clock, so it survives a restart;
 * after a power cut it is unknown until it is set again or comes from the network. Clock Auto shows it in the time
 * zone of the location, and "--:--" while either is unknown. */
#ifndef TIME_KEEPER_H
#define TIME_KEEPER_H

#include <stdint.h>

#include "base/store.h"
#include "manual_clock.h"
#include "settings.h"

/* Takes up what the chip's clock still holds. `manual` is initialised and not yet set. */
void time_keeper_start(manual_clock_t *manual, const settings_t *settings, store_t *store);

/* Call often: keeps the chip's clock after "Set" and after the network's time arrived, and publishes STORE_TIME once a
 * second. */
void time_keeper_step(uint32_t now_ms);

#endif
