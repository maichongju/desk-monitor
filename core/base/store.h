/* Data store: one slot per kind of data the UI can show, each with a freshness stamp (rec).
 * Providers publish a finished copy; readers copy a record out together with its freshness, so a
 * reader never sees a half-written record. Pure C, no LVGL, no platform headers except hal.h. */
#ifndef STORE_H
#define STORE_H

#include <stddef.h>
#include <stdint.h>

#include "hal.h"
#include "base/rec.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Add an id here when a new kind of data arrives; the table is fixed so nothing allocates. */
typedef enum : uint8_t {
    STORE_TIME,
    STORE_WEATHER,
    STORE_STOCKS,
    STORE_FLIGHTS,
    STORE_PRINTER,
    STORE_PRINTER_LINK,   /* the printer link's state and the printers found (printer/printer_link.h) */
    STORE_SYS,
    STORE_USAGE,    /* the Claude and ChatGPT limits (system/usage.h) */
    STORE_DEVICE,
#ifdef DASH_DEV_BUILD
    STORE_DEV,      /* developer statistics (system/devstats.h); not in a release build */
#endif
    STORE_COUNT
} store_id_t;

/* Where the current content came from. */
typedef enum : uint8_t {
    SRC_NONE = 0,   /* nothing published yet */
    SRC_LIVE,       /* from the provider, this run */
    SRC_CACHED      /* loaded from flash at boot; shown as stale until a live update replaces it */
} store_src_t;

typedef struct {
    rec_freshness_t freshness;   /* computed at the time of the call, never stored */
    store_src_t     src;
    uint16_t        version;     /* changes on every publish; redraw when it differs from last time */
    uint32_t        age_ms;      /* since the last publish; 0 while nothing was published */
} store_info_t;

typedef struct {
    rec_hdr_t   hdr;
    store_src_t src;
    void       *body;   /* storage owned by the caller, `size` bytes */
    size_t      size;
} store_slot_t;

typedef struct {
    store_slot_t       slots[STORE_COUNT];
    const hal_lock_t  *lock;   /* nullptr when only one task touches the store */
} store_t;

/* Empties every slot. `lock` may be nullptr and must outlive the store. */
void store_init(store_t *s, const hal_lock_t *lock);

/* Gives a slot its storage and update interval (`max_age_ms`: stale after one interval, offline
 * after three). Call once per id at startup, before any task publishes. False for a bad id, a
 * missing buffer or a zero interval. */
[[nodiscard]] bool store_bind(store_t *s, store_id_t id, void *body, size_t size, uint32_t max_age_ms);

/* Copies `size` bytes in and stamps the slot. `size` must equal the bound size, and `src` must be
 * SRC_LIVE or SRC_CACHED. A cached record is never reported fresh. */
[[nodiscard]] bool store_publish(store_t *s, store_id_t id, const void *data, size_t size,
                                 store_src_t src, uint32_t now_ms);

/* Replaces the body of a published record with the same data seen differently (another part of it shown): the
 * version changes so readers redraw, the age and source stay. False before the first publish. */
[[nodiscard]] bool store_amend(store_t *s, store_id_t id, const void *data, size_t size);

/* Freshness and version without copying the record. False for an unbound slot. */
[[nodiscard]] bool store_info(const store_t *s, store_id_t id, uint32_t now_ms, store_info_t *out);

/* Copies the record out together with its info, atomically. Returns false when the slot is unbound,
 * `size` does not match, or nothing was published yet (`out` is then untouched; `info` is filled
 * when the slot is bound). `info` may be nullptr. */
[[nodiscard]] bool store_read(const store_t *s, store_id_t id, void *out, size_t size,
                              uint32_t now_ms, store_info_t *info);

/* Short name for logs and stub pages: "time", "weather", ... */
const char *store_name(store_id_t id);

#ifdef __cplusplus
}
#endif
#endif
