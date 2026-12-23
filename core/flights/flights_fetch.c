#define LOG_TAG "flights"

#include "flights/flights_fetch.h"

#include <stdio.h>
#include <string.h>

#include "base/lockutil.h"
#include "base/logger.h"
#include "base/scheduler.h"

static uint32_t now_ms(const flights_fetch_t *f)
{
    return f->clock->now_ms(f->clock->ctx);
}

void flights_fetch_init(flights_fetch_t *f, const hal_http_t *http, const hal_clock_t *clock, store_t *store)
{
    memset(f, 0, sizeof *f);
    f->http = http;
    f->clock = clock;
    f->store = store;
    f->radius_nm = FLIGHT_RADIUS_NM;
}

bool flights_fetch_set_place(flights_fetch_t *f, double lat, double lon)
{
    lock_take(f->lock);
    bool changed = !(f->have_place && f->lat == lat && f->lon == lon);
    if (changed) {
        f->lat = lat;
        f->lon = lon;
        f->have_place = true;
        f->pos_done = false;   /* the planes around the new point, at once */
        f->gen++;
    }
    lock_give(f->lock);
    return changed;
}

bool flights_fetch_set_radius(flights_fetch_t *f, int radius_nm)
{
    if (radius_nm < 5 || radius_nm > 250) {
        return false;
    }
    lock_take(f->lock);
    bool changed = radius_nm != f->radius_nm;
    if (changed) {
        f->radius_nm = radius_nm;
        f->pos_done = false;   /* the planes in the new circle, at once */
        f->gen++;
    }
    lock_give(f->lock);
    return changed;
}

/* ---- cache (the lock is held) ---- */

static flights_cache_t *cache_find(flights_fetch_t *f, const char *hex)
{
    for (int i = 0; i < FLIGHTS_CACHE_SIZE; i++) {
        if (f->cache[i].used && strcmp(f->cache[i].hex, hex) == 0) {
            return &f->cache[i];
        }
    }
    return nullptr;
}

/* An entry for `hex`: the one it already has, else a free one, else the least recently seen. */
static flights_cache_t *cache_get(flights_fetch_t *f, const char *hex, uint32_t now)
{
    flights_cache_t *e = cache_find(f, hex);
    if (e != nullptr) {
        return e;
    }
    flights_cache_t *victim = &f->cache[0];
    for (int i = 0; i < FLIGHTS_CACHE_SIZE; i++) {
        if (!f->cache[i].used) {
            victim = &f->cache[i];
            break;
        }
        if ((int32_t)(f->cache[i].seen_ms - victim->seen_ms) < 0) {
            victim = &f->cache[i];
        }
    }
    memset(victim, 0, sizeof *victim);
    victim->used = true;
    snprintf(victim->hex, sizeof victim->hex, "%s", hex);
    victim->seen_ms = now;
    return victim;
}

/* The shown record of a plane: its position data with whatever the lookups have found. */
static void merge(const adsb_plane_t *p, const flights_cache_t *e, flight_t *out)
{
    *out = p->f;
    if (e == nullptr) {
        snprintf(out->type, sizeof out->type, "%s", p->type_code);
        return;
    }
    if (e->has_ac) {
        if (e->ac.type[0]) {
            snprintf(out->type, sizeof out->type, "%s", e->ac.type);
        }
        if (out->reg[0] == '\0') {
            snprintf(out->reg, sizeof out->reg, "%s", e->ac.reg);
        }
    }
    if (out->type[0] == '\0') {
        snprintf(out->type, sizeof out->type, "%s", p->type_code);
    }
    if (e->has_route) {
        snprintf(out->airline, sizeof out->airline, "%s", e->route.airline);
        snprintf(out->from, sizeof out->from, "%s", e->route.from);
        snprintf(out->to, sizeof out->to, "%s", e->route.to);
        snprintf(out->from_city, sizeof out->from_city, "%s", e->route.from_city);
        snprintf(out->to_city, sizeof out->to_city, "%s", e->route.to_city);
    }
    if (out->airline[0] == '\0' && e->has_ac) {   /* no route, so the owner stands in for the airline */
        snprintf(out->airline, sizeof out->airline, "%s", e->ac.owner);
    }
}

/* The lock is held: both jobs publish, and the record is built from state both change. */
static void publish(flights_fetch_t *f)
{
    memset(&f->rec, 0, sizeof f->rec);
    f->rec.radius_nm = (uint8_t)f->radius_nm;
    for (size_t i = 0; i < f->plane_count && i < FLIGHTS_MAX; i++) {
        merge(&f->planes[i], cache_find(f, f->planes[i].hex), &f->rec.f[i]);
        f->rec.count++;
    }
    if (!store_publish(f->store, STORE_FLIGHTS, &f->rec, sizeof f->rec, SRC_LIVE, now_ms(f))) {
        LOG_E("cannot publish the record");
    }
}

/* ---- network ---- */

/* Where a reply goes: each job has a buffer of its own. */
typedef struct {
    char   *buf;
    size_t  cap;
    size_t  len;
    bool    over;
} reply_t;

static bool collect(void *user, const void *data, size_t len)
{
    reply_t *r = user;
    if (len > r->cap - r->len) {
        r->over = true;
        return false;
    }
    memcpy(r->buf + r->len, data, len);
    r->len += len;
    return true;
}

/* One request; no lock is held. A 404 is a valid answer ("no such thing") and is not logged as a failure. */
static net_result_t get(flights_fetch_t *f, const char *url, const char *const *headers, const char *what, reply_t *reply,
                        uint32_t timeout_ms)
{
    reply->len = 0;
    reply->over = false;
    hal_http_req_t req = {.url = url, .headers = headers, .timeout_ms = timeout_ms, .cancelled = sched_cancelled};
    hal_http_result_t res = f->http->get(f->http->ctx, &req, collect, reply);
    net_result_t r = net_from_http(res);
    if (r.status == NET_CANCELLED) {
        LOG_I("%s: fetch dropped: not needed any more", what);
    } else if (r.status != NET_OK && r.status != NET_NOT_FOUND) {
        LOG_W("%s: fetch failed: %s (status %d)", what, net_status_name(r.status), res.status);
    }
    return r;
}

/* ---- positions ---- */

net_result_t flights_positions_run(void *user)
{
    flights_fetch_t *f = user;
    /* A new place or radius asks again at once, often within a second of the last request: wait first, then read the
     * settings, so that one request serves changes that come close together. */
    uint32_t since = now_ms(f) - f->asked_ms;
    if (f->asked && since < FLIGHTS_POSITION_GAP_MS) {
        f->clock->sleep_ms(f->clock->ctx, FLIGHTS_POSITION_GAP_MS - since);
    }
    lock_take(f->lock);
    bool have_place = f->have_place;
    double lat = f->lat, lon = f->lon;
    int radius_nm = f->radius_nm;
    unsigned gen = f->gen;
    lock_give(f->lock);
    if (!have_place) {
        return net_result(NET_OK);   /* nothing to ask yet */
    }

    char url[ADSBFI_URL_MAX];
    if (adsbfi_url(url, sizeof url, lat, lon, radius_nm) == 0) {
        LOG_E("positions: url does not fit");
        return net_result(NET_ERROR_OTHER);
    }
    reply_t reply = {.buf = f->reply, .cap = sizeof f->reply};
    net_result_t got = get(f, url, adsbfi_headers(), "positions", &reply, FLIGHTS_POSITION_TIMEOUT_MS);
    f->asked = true;
    f->asked_ms = now_ms(f);
    f->len = reply.len;
    f->overflow = reply.over;
    if (got.status != NET_OK) {
        return got;
    }
    adsb_plane_t fresh[FLIGHTS_MAX];
    size_t n = 0;
    adsb_status_t st = adsbfi_parse(f->reply, f->len, fresh, FLIGHTS_MAX, &n);
    if (st != ADSB_OK) {
        LOG_W("positions: reply not usable (%zu bytes, parser status %d)", f->len, (int)st);
        return (net_result_t){.status = NET_BAD_REPLY, .http_code = got.http_code};
    }

    uint32_t now = now_ms(f);
    lock_take(f->lock);
    if (gen != f->gen) {   /* the place or the radius changed while we waited: these are the wrong planes */
        lock_give(f->lock);
        LOG_I("positions: settings changed during the fetch, dropped");
        return net_result(NET_CANCELLED);
    }
    memcpy(f->planes, fresh, n * sizeof fresh[0]);
    f->plane_count = n;
    f->pos_done = true;
    f->pos_ms = now;
    for (size_t i = 0; i < n; i++) {
        flights_cache_t *e = cache_get(f, f->planes[i].hex, now);
        e->seen_ms = now;
        if (strcmp(e->callsign, f->planes[i].f.callsign) != 0) {   /* a new flight on the same aircraft */
            snprintf(e->callsign, sizeof e->callsign, "%s", f->planes[i].f.callsign);
            e->route_done = e->has_route = false;
            e->retry_ms = 0;
        }
    }
    publish(f);
    lock_give(f->lock);
    LOG_I("positions: %zu aircraft", n);
    return got;
}

/* ---- lookups ---- */

typedef struct {
    char hex[7];
    char callsign[FLIGHT_CALL_MAX];
    bool route;                 /* the route of the callsign, else the type of the aircraft */
    char url[ADSBDB_URL_MAX];
} lookup_t;

static bool waiting(const flights_cache_t *e, uint32_t now)
{
    return e->retry_ms != 0 && (int32_t)(now - e->retry_ms) < 0;
}

/* The next missing detail: the routes of every shown plane first, nearest first, then the types. False when there is
 * nothing to ask. The lock is held. */
static bool next_lookup(flights_fetch_t *f, uint32_t now, lookup_t *q)
{
    for (int pass = 0; pass < 2; pass++) {
        for (size_t i = 0; i < f->plane_count; i++) {
            const adsb_plane_t *p = &f->planes[i];
            flights_cache_t *e = cache_find(f, p->hex);
            if (e == nullptr || waiting(e, now)) {
                continue;
            }
            bool route = pass == 0;
            if (route ? e->route_done : e->ac_done) {
                continue;
            }
            size_t n = route ? adsbdb_url_callsign(q->url, sizeof q->url, p->f.callsign)
                             : adsbdb_url_aircraft(q->url, sizeof q->url, p->hex);
            if (n == 0) {   /* nothing to ask about (a callsign that is not a flight, an odd address) */
                if (route) {
                    e->route_done = true;
                } else {
                    e->ac_done = true;
                }
                continue;
            }
            q->route = route;
            snprintf(q->hex, sizeof q->hex, "%s", p->hex);
            snprintf(q->callsign, sizeof q->callsign, "%s", p->f.callsign);
            return true;
        }
    }
    return false;
}

/* The answer of one lookup goes into the cache. The lock is held. */
static void apply_lookup(flights_fetch_t *f, const lookup_t *q, net_result_t got, uint32_t now)
{
    flights_cache_t *e = cache_find(f, q->hex);
    if (e == nullptr || (q->route && strcmp(e->callsign, q->callsign) != 0)) {
        return;   /* the plane left, or flies another flight now: the answer is for nothing */
    }
    if (got.status == NET_CANCELLED) {
        return;   /* nobody wanted the answer (the page was left): not the plane's fault, ask again next time */
    }
    if (!net_succeeded(got)) {   /* the detail waits; the plane is shown without it for now */
        uint32_t wait = got.retry_after_ms > FLIGHTS_LOOKUP_RETRY_MS ? got.retry_after_ms : FLIGHTS_LOOKUP_RETRY_MS;
        e->retry_ms = now + wait;
        return;
    }
    if (q->route) {
        adsbdb_status_t st = got.status == NET_OK ? adsbdb_parse_route(f->dreply, f->dlen, &e->route) : ADSBDB_UNKNOWN;
        e->route_done = st != ADSBDB_BAD_JSON;
        e->has_route = st == ADSBDB_OK;   /* an airline without airports still names the airline */
        if (st == ADSBDB_BAD_JSON) {
            e->retry_ms = now + FLIGHTS_LOOKUP_RETRY_MS;
        }
    } else {
        adsbdb_status_t st = got.status == NET_OK ? adsbdb_parse_aircraft(f->dreply, f->dlen, &e->ac) : ADSBDB_UNKNOWN;
        e->ac_done = st != ADSBDB_BAD_JSON;
        e->has_ac = st == ADSBDB_OK;
        if (st == ADSBDB_BAD_JSON) {
            e->retry_ms = now + FLIGHTS_LOOKUP_RETRY_MS;
        }
    }
    publish(f);
}

net_result_t flights_details_run(void *user)
{
    flights_fetch_t *f = user;
    uint32_t now = now_ms(f);
    lookup_t q;
    lock_take(f->lock);
    bool any = next_lookup(f, now, &q);
    lock_give(f->lock);
    if (!any) {
        return net_result(NET_OK);
    }

    reply_t reply = {.buf = f->dreply, .cap = sizeof f->dreply};
    net_result_t got = get(f, q.url, adsbdb_headers(), q.route ? q.callsign : q.hex, &reply, FLIGHTS_HTTP_TIMEOUT_MS);
    f->dlen = reply.len;
    f->doverflow = reply.over;
    if (got.status == NET_OK && reply.over) {
        got = net_result(NET_BAD_REPLY);
    }

    lock_take(f->lock);
    apply_lookup(f, &q, got, now);
    lock_give(f->lock);
    return got;
}

net_result_t flights_fetch_run(void *user)
{
    flights_fetch_t *f = user;
    uint32_t now = now_ms(f);
    lock_take(f->lock);
    bool have_place = f->have_place;
    bool due = !f->pos_done || now - f->pos_ms >= FLIGHTS_POSITION_PERIOD_MS;
    lock_give(f->lock);
    if (!have_place) {
        return net_result(NET_OK);
    }
    return due ? flights_positions_run(f) : flights_details_run(f);
}
