#include "system/devstats.h"

#include <string.h>

static uint16_t sat16(uint32_t v)
{
    return v > UINT16_MAX ? UINT16_MAX : (uint16_t)v;
}

/* Drops the oldest sample when the history is full, then appends. */
static void push(uint16_t *hist, uint8_t count, uint16_t v)
{
    if (count == DEV_HISTORY_LEN) {
        memmove(hist, hist + 1, (DEV_HISTORY_LEN - 1) * sizeof *hist);
        count--;
    }
    hist[count] = v;
}

void devstats_init(devstats_t *d, store_t *store, uint32_t now_ms)
{
    *d = (devstats_t){.store = store, .start_ms = now_ms, .next_ms = now_ms + DEV_PERIOD_MS};
}

void devstats_frame(devstats_t *d, uint32_t render_us)
{
    d->frames++;
    d->frame_sum_us += render_us;
    if (render_us > d->frame_max_us) {
        d->frame_max_us = render_us;
    }
}

void devstats_heap(devstats_t *d, uint32_t free_bytes)
{
    d->heap_free = free_bytes;
    if (free_bytes > 0 && (d->heap_min == 0 || free_bytes < d->heap_min)) {
        d->heap_min = free_bytes;
    }
}

void devstats_tick(devstats_t *d, uint32_t now_ms)
{
    if ((int32_t)(now_ms - d->next_ms) < 0) {
        return;
    }
    dev_rec_t *r = &d->rec;
    r->fps = sat16(d->frames);
    r->frame_avg_us = d->frames > 0 ? sat16(d->frame_sum_us / d->frames) : 0;
    r->frame_max_us = sat16(d->frame_max_us);
    r->heap_free = d->heap_free;
    r->heap_min = d->heap_min;
    r->uptime_s = (now_ms - d->start_ms) / 1000;

    push(r->fps_hist, r->count, r->fps);
    push(r->frame_max_hist, r->count, sat16(d->frame_max_us / 100));
    push(r->heap_hist_kb, r->count, sat16(d->heap_free / 1024));
    if (r->count < DEV_HISTORY_LEN) {
        r->count++;
    }

    d->frames = d->frame_sum_us = d->frame_max_us = 0;
    d->next_ms += DEV_PERIOD_MS;
    if ((int32_t)(now_ms - d->next_ms) >= 0) {   /* a long stall: do not publish a burst to catch up */
        d->next_ms = now_ms + DEV_PERIOD_MS;
    }
    (void)store_publish(d->store, STORE_DEV, r, sizeof *r, SRC_LIVE, now_ms);
}
