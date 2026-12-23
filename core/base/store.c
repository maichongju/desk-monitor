#include "base/store.h"

#include <string.h>

static void take(const store_t *s)
{
    if (s->lock) {
        s->lock->lock(s->lock->ctx);
    }
}

static void give(const store_t *s)
{
    if (s->lock) {
        s->lock->unlock(s->lock->ctx);
    }
}

static bool bound(const store_t *s, store_id_t id)
{
    return id < STORE_COUNT && s->slots[id].body != nullptr;
}

static void fill_info(const store_slot_t *slot, uint32_t now_ms, store_info_t *out)
{
    rec_freshness_t f = rec_freshness(&slot->hdr, now_ms);
    if (slot->src == SRC_CACHED && f == REC_FRESH) {
        f = REC_STALE;
    }
    out->freshness = f;
    out->src = slot->src;
    out->version = slot->hdr.version;
    out->age_ms = slot->hdr.received ? now_ms - slot->hdr.updated_ms : 0;
}

void store_init(store_t *s, const hal_lock_t *lock)
{
    *s = (store_t){.lock = lock};
}

bool store_bind(store_t *s, store_id_t id, void *body, size_t size, uint32_t max_age_ms)
{
    if (id >= STORE_COUNT || body == nullptr || size == 0 || max_age_ms == 0) {
        return false;
    }
    store_slot_t *slot = &s->slots[id];
    take(s);
    *slot = (store_slot_t){.src = SRC_NONE, .body = body, .size = size};
    rec_init(&slot->hdr, max_age_ms);
    give(s);
    return true;
}

bool store_publish(store_t *s, store_id_t id, const void *data, size_t size, store_src_t src,
                   uint32_t now_ms)
{
    if (!bound(s, id) || data == nullptr || src == SRC_NONE || size != s->slots[id].size) {
        return false;
    }
    store_slot_t *slot = &s->slots[id];
    take(s);
    memcpy(slot->body, data, size);
    slot->src = src;
    rec_publish(&slot->hdr, now_ms);
    give(s);
    return true;
}

bool store_amend(store_t *s, store_id_t id, const void *data, size_t size)
{
    if (!bound(s, id) || data == nullptr || size != s->slots[id].size) {
        return false;
    }
    store_slot_t *slot = &s->slots[id];
    take(s);
    bool ok = slot->hdr.received;
    if (ok) {
        memcpy(slot->body, data, size);
        slot->hdr.version++;
    }
    give(s);
    return ok;
}

bool store_info(const store_t *s, store_id_t id, uint32_t now_ms, store_info_t *out)
{
    if (!bound(s, id)) {
        return false;
    }
    take(s);
    fill_info(&s->slots[id], now_ms, out);
    give(s);
    return true;
}

bool store_read(const store_t *s, store_id_t id, void *out, size_t size, uint32_t now_ms,
                store_info_t *info)
{
    if (!bound(s, id)) {
        return false;
    }
    const store_slot_t *slot = &s->slots[id];
    bool ok = false;
    take(s);
    if (info) {
        fill_info(slot, now_ms, info);
    }
    if (slot->hdr.received && out != nullptr && size == slot->size) {
        memcpy(out, slot->body, size);
        ok = true;
    }
    give(s);
    return ok;
}

const char *store_name(store_id_t id)
{
    static const char *const names[STORE_COUNT] = {
        [STORE_TIME] = "time",       [STORE_WEATHER] = "weather", [STORE_STOCKS] = "stocks",
        [STORE_FLIGHTS] = "flights", [STORE_PRINTER] = "printer", [STORE_PRINTER_LINK] = "printer_link", [STORE_SYS] = "sys", [STORE_USAGE] = "usage",
        [STORE_DEVICE] = "device",
#ifdef DASH_DEV_BUILD
        [STORE_DEV] = "dev",
#endif
    };
    return id < STORE_COUNT ? names[id] : "?";
}
