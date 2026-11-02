/* Telemetry state model + freshness logic. Pure C, no LVGL, no platform headers. */
#ifndef TELEMETRY_H
#define TELEMETRY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* A value that may be missing. A missing value must never be shown as 0. */
typedef struct {
    bool  valid;
    float v;
} opt_f32_t;

typedef struct {
    opt_f32_t cpu_usage;   /* percent 0..100 */
    opt_f32_t cpu_temp;    /* degrees C, optional */
    opt_f32_t gpu_usage;   /* percent 0..100 */
    opt_f32_t gpu_temp;    /* degrees C, optional */
    opt_f32_t ram_used;    /* GB */
    opt_f32_t ram_total;   /* GB */
    opt_f32_t net_rx;      /* MB/s */
    opt_f32_t net_tx;      /* MB/s */

    bool     received;        /* true once at least one update arrived */
    uint32_t last_update_ms;  /* monotonic ms clock at the last update */
} telemetry_t;

typedef enum {
    TELEMETRY_FRESH = 0,   /* age < 5 s */
    TELEMETRY_STALE,       /* 5 s <= age <= 15 s */
    TELEMETRY_OFFLINE      /* age > 15 s, or nothing received yet */
} telemetry_freshness_t;

#define TELEMETRY_STALE_AFTER_MS   5000u
#define TELEMETRY_OFFLINE_AFTER_MS 15000u

/* All fields invalid, nothing received. */
void telemetry_init(telemetry_t *s);

/* Set a field. NaN or negative input marks it invalid (never becomes 0). */
void opt_f32_set(opt_f32_t *f, float v);
void opt_f32_clear(opt_f32_t *f);

/* Record that a telemetry sample arrived at now_ms. */
void telemetry_mark_updated(telemetry_t *s, uint32_t now_ms);

/* Freshness from a monotonic ms clock (wrap-safe unsigned subtraction). */
telemetry_freshness_t telemetry_freshness(const telemetry_t *s, uint32_t now_ms);

/* Format a value with the given decimals; writes `missing` when invalid. */
void opt_f32_fmt(char *buf, size_t n, opt_f32_t f, int decimals, const char *missing);

/* Percent of used/total RAM; invalid if either is missing or total <= 0. */
opt_f32_t telemetry_ram_percent(const telemetry_t *s);

#ifdef __cplusplus
}
#endif
#endif
