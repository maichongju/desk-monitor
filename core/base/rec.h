/* Header shared by every data record in the store, and the freshness rule. Pure C. */
#ifndef REC_H
#define REC_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { REC_FRESH = 0, REC_STALE, REC_OFFLINE } rec_freshness_t;

typedef struct {
    bool     received;    /* true once the record has been published at least once */
    uint32_t updated_ms;  /* monotonic ms at the last good update */
    uint32_t max_age_ms;  /* expected update interval; 0 is treated as never fresh */
    uint16_t version;     /* bumped on every publish; the UI redraws when it changes */
} rec_hdr_t;

/* Stale after max_age, offline after three times max_age. Never received is offline. */
#define REC_OFFLINE_FACTOR 3u

void rec_init(rec_hdr_t *h, uint32_t max_age_ms);

/* Call after the record body is complete. */
void rec_publish(rec_hdr_t *h, uint32_t now_ms);

/* Wrap-safe: uses unsigned subtraction on the ms clock. */
rec_freshness_t rec_freshness(const rec_hdr_t *h, uint32_t now_ms);

/* Whether stale data of one feed is a fault worth a warning: only while its job is being run. The job of a feed
 * nothing on screen needs is paused, so its data ages with nothing wrong. A job just resumed gets REC_WATCH_GRACE_MS
 * to fetch before what it left behind counts. */
constexpr uint32_t REC_WATCH_GRACE_MS = 15'000;   /* longer than a request's timeout */

typedef struct {
    bool     fetching, settled;   /* settled: fetching for the whole grace time */
    uint32_t since_ms;
} rec_watch_t;   /* zero is a feed that is not fetched */

/* Call when the job is paused or resumed; repeating the same state changes nothing. */
void rec_watch_set(rec_watch_t *w, bool fetching, uint32_t now_ms);

/* True when a stale or missing record of this feed is to be warned about. */
[[nodiscard]] bool rec_watch_counts(rec_watch_t *w, uint32_t now_ms);

#ifdef __cplusplus
}
#endif
#endif
