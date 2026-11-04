#include "system/telemetry.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

void opt_f32_clear(opt_f32_t *f)
{
    f->valid = false;
    f->v = 0.0f;
}

void opt_f32_set(opt_f32_t *f, float v)
{
    if (isnan(v) || isinf(v) || v < 0.0f) {
        opt_f32_clear(f);
        return;
    }
    f->valid = true;
    f->v = v;
}

void telemetry_init(telemetry_t *s)
{
    memset(s, 0, sizeof(*s));
}

void telemetry_mark_updated(telemetry_t *s, uint32_t now_ms)
{
    s->received = true;
    s->last_update_ms = now_ms;
}

telemetry_freshness_t telemetry_freshness(const telemetry_t *s, uint32_t now_ms)
{
    if (!s->received) {
        return TELEMETRY_OFFLINE;
    }
    uint32_t age = now_ms - s->last_update_ms; /* wrap-safe */
    if (age < TELEMETRY_STALE_AFTER_MS) {
        return TELEMETRY_FRESH;
    }
    if (age <= TELEMETRY_OFFLINE_AFTER_MS) {
        return TELEMETRY_STALE;
    }
    return TELEMETRY_OFFLINE;
}

void opt_f32_fmt(char *buf, size_t n, opt_f32_t f, int decimals, const char *missing)
{
    if (n == 0) {
        return;
    }
    if (!f.valid) {
        snprintf(buf, n, "%s", missing);
        return;
    }
    snprintf(buf, n, "%.*f", decimals, (double)f.v);
}

opt_f32_t telemetry_ram_percent(const telemetry_t *s)
{
    opt_f32_t r = {false, 0.0f};
    if (s->ram_used.valid && s->ram_total.valid && s->ram_total.v > 0.0f) {
        opt_f32_set(&r, s->ram_used.v * 100.0f / s->ram_total.v);
    }
    return r;
}

void sys_history_push(sys_history_t *h, const telemetry_t *s)
{
    opt_f32_t mem = telemetry_ram_percent(s);
    const opt_f32_t *src[SYS_SERIES_COUNT] = {
        [SYS_SERIES_CPU] = &s->cpu_usage, [SYS_SERIES_GPU] = &s->gpu_usage,
        [SYS_SERIES_DOWN] = &s->net_rx,   [SYS_SERIES_UP] = &s->net_tx,
        [SYS_SERIES_MEM] = &mem,
    };
    for (size_t k = 0; k < SYS_SERIES_COUNT; k++) {
        h->v[k][h->head] = src[k]->valid ? src[k]->v : NAN;
    }
    h->head = (uint8_t)((h->head + 1) % SYS_HISTORY_LEN);
    if (h->count < SYS_HISTORY_LEN) {
        h->count++;
    }
}

bool sys_history_get(const sys_history_t *h, sys_series_t series, size_t i, float *out)
{
    if (series >= SYS_SERIES_COUNT || i >= h->count) {
        return false;
    }
    size_t oldest = (h->head + SYS_HISTORY_LEN - h->count) % SYS_HISTORY_LEN;
    float v = h->v[series][(oldest + i) % SYS_HISTORY_LEN];
    if (isnan(v)) {
        return false;
    }
    *out = v;
    return true;
}
