#ifndef FAKE_TELEMETRY_H
#define FAKE_TELEMETRY_H

#include <stdbool.h>
#include <stdint.h>

#include "telemetry.h"

typedef enum {
    FAKE_LIVE = 0,   /* updates every second, fresh */
    FAKE_STALE,      /* updates arrive, but sample age is pinned at ~8 s */
    FAKE_OFFLINE     /* no updates; age pinned past the offline limit */
} fake_mode_t;

typedef struct {
    fake_mode_t mode;
    bool        temp_missing;
    uint32_t    next_tick_ms;
    float       rx_walk, tx_walk;
    unsigned    rng;
} fake_telemetry_t;

void fake_init(fake_telemetry_t *f);

/* Call often with the monotonic ms clock; updates `s` at about 1 Hz. */
void fake_step(fake_telemetry_t *f, telemetry_t *s, uint32_t now_ms);

#endif
