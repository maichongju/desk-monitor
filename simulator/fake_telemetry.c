#include "fake_telemetry.h"

#include <math.h>

static float frand(fake_telemetry_t *f) /* 0..1 */
{
    f->rng = f->rng * 1664525u + 1013904223u;
    return (float)((f->rng >> 8) & 0xFFFF) / 65535.0f;
}

static float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

void fake_init(fake_telemetry_t *f)
{
    f->mode = FAKE_LIVE;
    f->temp_missing = false;
    f->next_tick_ms = 0;
    f->rx_walk = 12.0f;
    f->tx_walk = 2.0f;
    f->rng = 12345u;
}

void fake_step(fake_telemetry_t *f, telemetry_t *s, uint32_t now_ms)
{
    if (f->mode == FAKE_OFFLINE && s->received) {
        /* Frozen: no new data; pin the age beyond the offline limit. */
        s->last_update_ms = now_ms - (TELEMETRY_OFFLINE_AFTER_MS + 5000u);
        return;
    }
    if ((int32_t)(now_ms - f->next_tick_ms) < 0) {
        if (f->mode == FAKE_STALE && s->received) {
            s->last_update_ms = now_ms - 8000u; /* keep the sample ~8 s old */
        }
        return;
    }
    f->next_tick_ms = now_ms + 1000u;

    float t = (float)now_ms / 1000.0f;

    opt_f32_set(&s->cpu_usage, clampf(40.0f + 30.0f * sinf(t * 0.35f) + 12.0f * (frand(f) - 0.5f), 1, 100));
    opt_f32_set(&s->gpu_usage, clampf(55.0f + 38.0f * sinf(t * 0.21f + 1.0f) + 8.0f * (frand(f) - 0.5f), 1, 100));
    opt_f32_set(&s->ram_total, 32.0f);
    opt_f32_set(&s->ram_used, clampf(14.0f + 4.0f * sinf(t * 0.05f) + 0.6f * (frand(f) - 0.5f), 1, 32));

    f->rx_walk = clampf(f->rx_walk + 6.0f * (frand(f) - 0.5f), 0.1f, 95.0f);
    f->tx_walk = clampf(f->tx_walk + 2.0f * (frand(f) - 0.5f), 0.0f, 20.0f);
    opt_f32_set(&s->net_rx, f->rx_walk);
    opt_f32_set(&s->net_tx, f->tx_walk);

    if (f->temp_missing) {
        opt_f32_clear(&s->cpu_temp);
        opt_f32_clear(&s->gpu_temp);
    } else {
        opt_f32_set(&s->cpu_temp, 52.0f + 14.0f * sinf(t * 0.35f + 0.4f));
        opt_f32_set(&s->gpu_temp, 61.0f + 16.0f * sinf(t * 0.21f + 1.2f));
    }

    telemetry_mark_updated(s, now_ms);
    if (f->mode == FAKE_STALE) {
        s->last_update_ms = now_ms - 8000u;
    } else if (f->mode == FAKE_OFFLINE) {
        s->last_update_ms = now_ms - (TELEMETRY_OFFLINE_AFTER_MS + 5000u);
    }
}
