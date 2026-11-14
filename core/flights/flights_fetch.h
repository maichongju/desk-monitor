/* The flights job: keeps STORE_FLIGHTS up to date for the aircraft around the home point. Positions come from
 * adsb.lol every FLIGHTS_POSITION_PERIOD_MS; for each new plane adsbdb is asked once for its route and airline and
 * once for its type, and the answers are kept in a small cache so a plane costs two requests however long it stays.
 *
 * The scheduler calls flights_fetch_run() every FLIGHTS_RUN_PERIOD_MS; each call makes at most one request (the
 * positions when due, else the most useful missing lookup, nearest plane first), so calls are spaced and the net
 * task is never held for long. A failed position request returns false, which backs the job off. A failed lookup
 * does not: the plane is shown without that detail and tried again later. Pure C; the network comes in through
 * hal_http_t, so tests use a fake. */
#ifndef FLIGHTS_FETCH_H
#define FLIGHTS_FETCH_H

#include <stddef.h>
#include <stdint.h>

#include "hal.h"
#include "base/store.h"
#include "flights/adsbdb.h"
#include "flights/adsblol.h"
#include "flights/flights.h"

#ifdef __cplusplus
extern "C" {
#endif

constexpr uint32_t FLIGHTS_RUN_PERIOD_MS = 1'000;        /* also the pace of the lookups after a new plane shows up */
constexpr uint32_t FLIGHTS_POSITION_PERIOD_MS = 8'000;
constexpr uint32_t FLIGHTS_HTTP_TIMEOUT_MS = 10'000;
constexpr uint32_t FLIGHTS_LOOKUP_RETRY_MS = 60'000;     /* a lookup that failed is tried again after this */
constexpr int      FLIGHTS_CACHE_SIZE = 64;              /* planes remembered; the least recently seen is dropped */

typedef struct {
    bool           used;
    char           hex[7];
    char           callsign[FLIGHT_CALL_MAX];   /* the callsign the route was asked for */
    bool           route_done, has_route;       /* asked (answered or "unknown"); the answer holds a route */
    bool           ac_done, has_ac;
    uint32_t       seen_ms;                     /* last time the plane was in a position reply */
    uint32_t       retry_ms;                    /* a failed lookup waits until then; 0 = no wait */
    adsbdb_route_t route;
    adsbdb_aircraft_t ac;
} flights_cache_t;

typedef struct {
    const hal_http_t  *http;
    const hal_clock_t *clock;
    store_t           *store;
    double             lat, lon;
    bool               have_place;
    int                radius_nm;
    bool               pos_done;
    uint32_t           pos_ms;                  /* when the positions were last fetched */
    flights_cache_t    cache[FLIGHTS_CACHE_SIZE];
    adsb_plane_t       planes[FLIGHTS_MAX];     /* the aircraft of the last position reply, nearest first */
    size_t             plane_count;
    flights_rec_t      rec;                     /* what was last published */
    char               reply[ADSBLOL_REPLY_MAX];
    size_t             len;
    bool               overflow;
} flights_fetch_t;

/* Everything passed in must outlive `f`. Nothing is requested until a place is set. */
void flights_fetch_init(flights_fetch_t *f, const hal_http_t *http, const hal_clock_t *clock, store_t *store);

/* The home point the radar is centred on (degrees). A new point makes the positions due at once; the cache is kept. */
void flights_fetch_set_place(flights_fetch_t *f, double lat, double lon);

/* How far from home planes are asked for, in nautical miles (flights_radius_nm()). A new radius makes the positions
 * due at once; the cache is kept. Values below 5 or above 250 (the service's limit) are ignored. */
void flights_fetch_set_radius(flights_fetch_t *f, int radius_nm);

/* One run, for sched_spec_t.run with `user` = the flights_fetch_t. True when nothing that matters failed. */
bool flights_fetch_run(void *user);

#ifdef __cplusplus
}
#endif
#endif
