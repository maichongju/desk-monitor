#include "base/rec.h"

void rec_init(rec_hdr_t *h, uint32_t max_age_ms)
{
    h->received = false;
    h->updated_ms = 0;
    h->max_age_ms = max_age_ms;
    h->version = 0;
}

void rec_publish(rec_hdr_t *h, uint32_t now_ms)
{
    h->received = true;
    h->updated_ms = now_ms;
    h->version++;
}

rec_freshness_t rec_freshness(const rec_hdr_t *h, uint32_t now_ms)
{
    if (!h->received || h->max_age_ms == 0) {
        return REC_OFFLINE;
    }
    uint32_t age = now_ms - h->updated_ms;
    if (age < h->max_age_ms) {
        return REC_FRESH;
    }
    if (age <= h->max_age_ms * REC_OFFLINE_FACTOR) {
        return REC_STALE;
    }
    return REC_OFFLINE;
}

void rec_watch_set(rec_watch_t *w, bool fetching, uint32_t now_ms)
{
    if (fetching == w->fetching) {
        return;
    }
    *w = (rec_watch_t){.fetching = fetching, .since_ms = now_ms};
}

bool rec_watch_counts(rec_watch_t *w, uint32_t now_ms)
{
    if (w->fetching && !w->settled) {
        w->settled = now_ms - w->since_ms >= REC_WATCH_GRACE_MS;   /* latched, so the clock's wrap cannot undo it */
    }
    return w->fetching && w->settled;
}
