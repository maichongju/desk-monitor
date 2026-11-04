/* The city search behind Settings > Time & place > Location, Manual: the user types a name, this asks
 * Open-Meteo's geocoding service for the best few matches and returns them as places. Nothing is kept
 * on the device; the chosen place is saved through settings_set_place(). Names come back in English
 * (language=en) because the built-in fonts are Latin only. Pure C; the network comes in through
 * hal_http_t, so tests use a fake. */
#ifndef GEOCODE_H
#define GEOCODE_H

#include <stddef.h>
#include <stdint.h>

#include "hal.h"
#include "place/place.h"

#ifdef __cplusplus
extern "C" {
#endif

constexpr size_t   GEOCODE_MAX_RESULTS = 3;           /* matches shown as chips */
constexpr size_t   GEOCODE_QUERY_MAX = 48;            /* bytes of typed text that are searched */
constexpr size_t   GEOCODE_URL_MAX = 256;             /* always holds the URL for a maximal, fully encoded query */
constexpr size_t   GEOCODE_REPLY_MAX = 4096;          /* three results are about 1.2 KB, with room for extra fields */
constexpr uint32_t GEOCODE_HTTP_TIMEOUT_MS = 10'000;

typedef enum {
    GEOCODE_OK = 0,
    GEOCODE_NO_MATCH,    /* the service answered with no place */
    GEOCODE_BAD_QUERY,   /* nothing but spaces typed */
    GEOCODE_NETWORK,     /* no connection, timeout or server error: the typed text is kept for a retry */
    GEOCODE_BAD_REPLY    /* not JSON, an API error or too big */
} geocode_status_t;

/* Writes the search URL for the typed text: trimmed, cut to GEOCODE_QUERY_MAX bytes and percent-encoded.
 * Returns the length, or 0 when the text is empty after trimming or the URL does not fit in `cap`. */
size_t geocode_url(char *buf, size_t cap, const char *query);

/* Reads a reply into at most `max` places. An entry without a name or coordinates is skipped.
 * `*count` is the number stored. BAD_REPLY for text that is not JSON or is {"error":true,...}; a reply with
 * no "results" member is NO_MATCH (that is what the service sends when nothing matches). */
geocode_status_t geocode_parse(const char *text, size_t len, place_info_t *out, size_t max, size_t *count);

typedef struct {
    const hal_http_t *http;
    char              reply[GEOCODE_REPLY_MAX];
    size_t            len;
    bool              overflow;
} geocode_t;

/* `http` must outlive `g`. */
void geocode_init(geocode_t *g, const hal_http_t *http);

/* Blocks until the reply is in (up to GEOCODE_HTTP_TIMEOUT_MS), so only the net task calls it (city_search.h
 * does that for the UI). Fills up to `max` places, best match first, and sets `*count`. It never logs, because
 * it may run on a worker task while the logger is in use elsewhere. */
geocode_status_t geocode_search(geocode_t *g, const char *query, place_info_t *out, size_t max, size_t *count);

#ifdef __cplusplus
}
#endif
#endif
