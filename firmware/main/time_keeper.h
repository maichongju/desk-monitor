/* The time on the board. A time set by hand is kept in the chip's clock, so it survives a restart; after a power cut
 * the time is unknown until it is set again or comes from the network. */
#ifndef TIME_KEEPER_H
#define TIME_KEEPER_H

#include <stdint.h>

#include "base/store.h"
#include "manual_clock.h"
#include "settings.h"

/* Takes up what the chip's clock still holds. `manual` is initialised and not yet set. */
void time_keeper_start(manual_clock_t *manual, const settings_t *settings, store_t *store);

/* Call often: keeps the chip's clock after "Set", and publishes STORE_TIME once a second. */
void time_keeper_step(uint32_t now_ms);

/* The network's time, UTC. For stage 3: nothing calls it yet. */
void time_keeper_from_network(int64_t unix_ms);

#endif
