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

/* The last SYS_HISTORY_LEN values of the four trended series, one per received sample, oldest first when read.
 * The device keeps this itself; the agent never sends history. A missing value is stored as NaN (a gap). */
constexpr size_t SYS_HISTORY_LEN = 60;

typedef enum : uint8_t { SYS_SERIES_CPU, SYS_SERIES_GPU, SYS_SERIES_DOWN, SYS_SERIES_UP, SYS_SERIES_COUNT } sys_series_t;

typedef struct {
    float   v[SYS_SERIES_COUNT][SYS_HISTORY_LEN];
    uint8_t head;    /* where the next value goes */
    uint8_t count;   /* values held, up to SYS_HISTORY_LEN */
} sys_history_t;

constexpr size_t TELEMETRY_DISKS_MAX = 8;
constexpr size_t TELEMETRY_NAME_MAX = 32;   /* with the terminator; a longer name is cut */

typedef struct {
    char    id[8];      /* "C:" */
    float   used_pct;   /* 0..100 */
    float   total_gb;   /* above 0 */
} telemetry_disk_t;

typedef struct {
    opt_f32_t cpu_usage;   /* percent 0..100 */
    opt_f32_t cpu_temp;    /* degrees C, optional */
    opt_f32_t cpu_clock;   /* GHz */
    opt_f32_t cpu_power;   /* W */
    opt_f32_t cpu_tdp;     /* W, the full scale of the power bar */
    opt_f32_t gpu_usage;   /* percent 0..100 */
    opt_f32_t gpu_temp;    /* degrees C, optional */
    opt_f32_t gpu_clock;   /* GHz */
    opt_f32_t vram_used;   /* GB */
    opt_f32_t vram_total;  /* GB */
    opt_f32_t ram_used;    /* GB */
    opt_f32_t ram_total;   /* GB */
    opt_f32_t net_rx;      /* MB/s (10^6 bytes) */
    opt_f32_t net_tx;      /* MB/s */
    opt_f32_t ping_ms;     /* absent while the ping fails */
    opt_f32_t disk_read;   /* MB/s, all drives together */
    opt_f32_t disk_write;  /* MB/s */
    char      gpu_name[TELEMETRY_NAME_MAX];   /* "" = unknown */
    char      net_name[TELEMETRY_NAME_MAX];   /* adapter, "" = unknown */
    uint8_t   disk_count;
    telemetry_disk_t disks[TELEMETRY_DISKS_MAX];

    /* Bookkeeping: kept when a new sample replaces the values above. */
    sys_history_t hist;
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

/* Appends the trended values of `s` (a missing one becomes a gap). */
void sys_history_push(sys_history_t *h, const telemetry_t *s);

/* Value `i` of a series, 0 = oldest held. False for a gap or an index past the end; `out` is then untouched. */
[[nodiscard]] bool sys_history_get(const sys_history_t *h, sys_series_t series, size_t i, float *out);

/* Percent of used/total RAM; invalid if either is missing or total <= 0. */
opt_f32_t telemetry_ram_percent(const telemetry_t *s);

#ifdef __cplusplus
}
#endif
#endif
