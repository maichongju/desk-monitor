#include "telemetry.h"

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
