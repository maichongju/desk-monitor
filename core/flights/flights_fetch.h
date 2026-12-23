/* The flights jobs: keep STORE_FLIGHTS up to date for the aircraft around the home point. Positions come from
 * adsb.fi every FLIGHTS_POSITION_PERIOD_MS; for each new plane adsbdb is asked once for its route and airline and
 * once for its type, and the answers are kept in a small cache so a plane costs two requests however long it stays.
 *
 * Two scheduler jobs, so the slow decoration never holds up the radar and the net manager can run them side by side:
 *   flights_positions_run  every FLIGHTS_POSITION_PERIOD_MS, high priority: one request, the planes around home.
 *   flights_details_run    every FLIGHTS_RUN_PERIOD_MS, low priority: at most one lookup, the nearest plane's route
 *                          before its type, then the next plane's.
 * Each returns a net_result_t. A failed lookup also marks the plane to be tried again later, and is shown without
 * that detail meanwhile. flights_fetch_run() does both from one call (positions when due, else a lookup) for a single
 * task and the tests. Pure C; the network comes in through hal_http_t, so tests use a fake.
 *
 * The UI task may call the setters while workers run: they only touch the settings under the lock, and a run that
 * was overtaken by a change returns NET_CANCELLED without publishing. */
#ifndef FLIGHTS_FETCH_H
#define FLIGHTS_FETCH_H

#include <stddef.h>
#include <stdint.h>

#include "hal.h"
#include "base/net_status.h"
#include "base/store.h"
#include "flights/adsbdb.h"
#include "flights/adsbfi.h"
#include "flights/flights.h"

#ifdef __cplusplus
extern "C" {
#endif

constexpr uint32_t FLIGHTS_RUN_PERIOD_MS = 1'000;        /* also the pace of the lookups after a new plane shows up */
constexpr uint32_t FLIGHTS_POSITION_PERIOD_MS = 8'000;
constexpr uint32_t FLIGHTS_POSITION_GAP_MS = 1'200;      /* adsb.fi refuses a second request within a second */
constexpr uint32_t FLIGHTS_HTTP_TIMEOUT_MS = 10'000;     /* an adsbdb lookup */
constexpr uint32_t FLIGHTS_POSITION_TIMEOUT_MS = 20'000; /* a slow answer is worth the wait; only a worker waits */
constexpr uint32_t FLIGHTS_LOOKUP_RETRY_MS = 60'000;     /* a lookup that failed is tried again after this */
constexpr int      FLIGHTS_CACHE_SIZE = 64;              /* planes remembered; the least recently seen is dropped */
constexpr size_t   FLIGHTS_DETAIL_REPLY_MAX = 16 * 1024; /* an adsbdb answer is about 1 KB */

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
    const hal_lock_t  *lock;                    /* set after init when the UI and workers share `f`; nullptr = one task.
                                                   Guards everything below up to the reply buffers. */
    double             lat, lon;
    bool               have_place;
    int                radius_nm;
    unsigned           gen;                     /* counts changes of place and radius, so a run can tell it was overtaken */
    bool               pos_done;
    uint32_t           pos_ms;                  /* when the positions were last fetched */
    flights_cache_t    cache[FLIGHTS_CACHE_SIZE];
    adsb_plane_t       planes[FLIGHTS_MAX];     /* the aircraft of the last position reply, nearest first */
    size_t             plane_count;
    flights_rec_t      rec;                     /* what was last published */
    bool               asked;                   /* the positions job's own: its last request ended at asked_ms */
    uint32_t           asked_ms;
    char               reply[ADSBFI_REPLY_MAX];          /* the positions job's reply */
    size_t             len;
    bool               overflow;
    char               dreply[FLIGHTS_DETAIL_REPLY_MAX];  /* the details job's reply: its own, because both jobs may run at once */
    size_t             dlen;
    bool               doverflow;
} flights_fetch_t;

/* Everything passed in must outlive `f`. Nothing is requested until a place is set. */
void flights_fetch_init(flights_fetch_t *f, const hal_http_t *http, const hal_clock_t *clock, store_t *store);

/* The home point the radar is centred on (degrees). A new point makes the positions due at once (trigger the positions
 * job when this returns true); the cache is kept. */
bool flights_fetch_set_place(flights_fetch_t *f, double lat, double lon);

/* How far from home planes are asked for, in nautical miles (flights_radius_nm()). A new radius makes the positions
 * due at once (true when it changed); the cache is kept. Values below 5 or above 250 (the service's limit) are ignored. */
bool flights_fetch_set_radius(flights_fetch_t *f, int radius_nm);

/* The two scheduler jobs, for sched_spec_t.run_net with `user` = the flights_fetch_t. */
net_result_t flights_positions_run(void *user);
net_result_t flights_details_run(void *user);

/* Both in one call, for a single task: the positions when due, else one lookup. */
net_result_t flights_fetch_run(void *user);

#ifdef __cplusplus
}
#endif
#endif
