/* Developer statistics: how fast the UI draws and how much memory is left, kept as the latest numbers plus the
 * last minute of history. Built only into developer builds (DASH_DEV_BUILD); a release build has none of it.
 * The platform feeds the counters, devstats_tick() publishes STORE_DEV once a second, and the top bar readout
 * reads it like any other page. Pure C, no LVGL, no platform headers. */
#ifndef DEVSTATS_H
#define DEVSTATS_H

#include <stdint.h>

#include "base/store.h"

#ifdef __cplusplus
extern "C" {
#endif

constexpr int      DEV_HISTORY_LEN = 60;       /* one sample a second */
constexpr uint32_t DEV_PERIOD_MS = 1'000;

/* STORE_DEV body. A value of 0 where unknown is shown as a dash (the simulator has no heap figure). */
typedef struct {
    uint16_t fps;                          /* frames drawn in the last second */
    uint16_t frame_avg_us, frame_max_us;   /* render time of those frames; saturates at 65 ms */
    uint32_t heap_free;                    /* bytes; 0 = unknown */
    uint32_t heap_min;                     /* lowest free value since boot; 0 = unknown */
    uint32_t uptime_s;

    uint8_t  count;                        /* samples in the history, oldest first */
    uint16_t fps_hist[DEV_HISTORY_LEN];
    uint16_t frame_max_hist[DEV_HISTORY_LEN];   /* worst frame of each second, in 100 us steps */
    uint16_t heap_hist_kb[DEV_HISTORY_LEN];
} dev_rec_t;

typedef struct {
    store_t  *store;
    uint32_t  start_ms, next_ms;
    uint32_t  frames, frame_sum_us, frame_max_us;   /* of the second in progress */
    uint32_t  heap_free, heap_min;
    dev_rec_t rec;
} devstats_t;

/* `store` must have STORE_DEV bound to a dev_rec_t. */
void devstats_init(devstats_t *d, store_t *store, uint32_t now_ms);

/* One finished frame and the time its drawing took. */
void devstats_frame(devstats_t *d, uint32_t render_us);

/* The heap now; the lowest value is kept here, so the platform only reads its free size. */
void devstats_heap(devstats_t *d, uint32_t free_bytes);

/* Closes the second and publishes the record when one has passed. Cheap otherwise; call it often. */
void devstats_tick(devstats_t *d, uint32_t now_ms);

#ifdef __cplusplus
}
#endif
#endif
