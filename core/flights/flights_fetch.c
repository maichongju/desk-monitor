#define LOG_TAG "flights"

#include "flights/flights_fetch.h"

#include <stdio.h>
#include <string.h>

#include "base/logger.h"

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

void flights_fetch_set_place(flights_fetch_t *f, double lat, double lon)
{
    if (f->have_place && f->lat == lat && f->lon == lon) {
        return;
    }
    f->lat = lat;
    f->lon = lon;
    f->have_place = true;
    f->pos_done = false;   /* the planes around the new point, at once */
}

void flights_fetch_set_radius(flights_fetch_t *f, int radius_nm)
{
    if (radius_nm < 5 || radius_nm > 250 || radius_nm == f->radius_nm) {
        return;
    }
    f->radius_nm = radius_nm;
    f->pos_done = false;   /* the planes in the new circle, at once */
}

/* ---- cache ---- */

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

static bool collect(void *user, const void *data, size_t len)
{
    flights_fetch_t *f = user;
    if (len > sizeof f->reply - f->len) {
        f->overflow = true;
        return false;
    }
    memcpy(f->reply + f->len, data, len);
    f->len += len;
    return true;
}

static const char *describe(hal_http_err_t err)
{
    switch (err) {
    case HAL_HTTP_OK:          return "ok";
    case HAL_HTTP_ERR_NETWORK: return "no connection";
    case HAL_HTTP_ERR_TIMEOUT: return "timeout";
    case HAL_HTTP_ERR_STATUS:  return "server error";
    default:                   return "reply too big";
    }
}

typedef enum { GET_OK, GET_FAILED, GET_NOT_FOUND } get_t;

static get_t get(flights_fetch_t *f, const char *url, const char *const *headers, const char *what)
{
    f->len = 0;
    f->overflow = false;
    hal_http_req_t req = {.url = url, .headers = headers, .timeout_ms = FLIGHTS_HTTP_TIMEOUT_MS};
    hal_http_result_t res = f->http->get(f->http->ctx, &req, collect, f);
    if (res.err == HAL_HTTP_OK) {
        return GET_OK;
    }
    if (res.err == HAL_HTTP_ERR_STATUS && res.status == 404) {
        return GET_NOT_FOUND;
    }
    LOG_W("%s: fetch failed: %s (status %d)", what, describe(res.err), res.status);
    return GET_FAILED;
}

/* ---- positions ---- */

static bool run_positions(flights_fetch_t *f, uint32_t now)
{
    char url[ADSBLOL_URL_MAX];
    if (adsblol_url(url, sizeof url, f->lat, f->lon, f->radius_nm) == 0) {
        LOG_E("positions: url does not fit");
        return false;
    }
    if (get(f, url, adsblol_headers(), "positions") != GET_OK) {
        return false;
    }
    adsb_plane_t fresh[FLIGHTS_MAX];
    size_t n = 0;
    adsb_status_t st = adsblol_parse(f->reply, f->len, fresh, FLIGHTS_MAX, &n);
    if (st != ADSB_OK) {
        LOG_W("positions: reply not usable (%zu bytes, parser status %d)", f->len, (int)st);
        return false;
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
    LOG_I("positions: %zu aircraft", n);
    return true;
}

/* ---- lookups ---- */

static bool waiting(const flights_cache_t *e, uint32_t now)
{
    return e->retry_ms != 0 && (int32_t)(now - e->retry_ms) < 0;
}

/* One missing detail, the nearest plane's route before its type, then the next plane's. True when a request was made. */
static bool run_lookup(flights_fetch_t *f, uint32_t now)
{
    for (int pass = 0; pass < 2; pass++) {   /* routes of every shown plane first, then types */
        for (size_t i = 0; i < f->plane_count; i++) {
            const adsb_plane_t *p = &f->planes[i];
            flights_cache_t *e = cache_find(f, p->hex);
            if (e == nullptr || waiting(e, now)) {
                continue;
            }
            char url[ADSBDB_URL_MAX];
            bool route = pass == 0;
            if (route ? e->route_done : e->ac_done) {
                continue;
            }
            size_t n = route ? adsbdb_url_callsign(url, sizeof url, p->f.callsign)
                             : adsbdb_url_aircraft(url, sizeof url, p->hex);
            if (n == 0) {   /* nothing to ask about (a callsign that is not a flight, an odd address) */
                if (route) {
                    e->route_done = true;
                } else {
                    e->ac_done = true;
                }
                continue;
            }
            get_t g = get(f, url, adsbdb_headers(), route ? p->f.callsign : p->hex);
            if (g == GET_FAILED) {
                e->retry_ms = now + FLIGHTS_LOOKUP_RETRY_MS;
                return true;   /* the detail waits; positions go on */
            }
            if (route) {
                adsbdb_status_t st = g == GET_OK ? adsbdb_parse_route(f->reply, f->len, &e->route) : ADSBDB_UNKNOWN;
                e->route_done = st != ADSBDB_BAD_JSON;
                e->has_route = st == ADSBDB_OK;   /* an airline without airports still names the airline */
                if (st == ADSBDB_BAD_JSON) {
                    e->retry_ms = now + FLIGHTS_LOOKUP_RETRY_MS;
                }
            } else {
                adsbdb_status_t st = g == GET_OK ? adsbdb_parse_aircraft(f->reply, f->len, &e->ac) : ADSBDB_UNKNOWN;
                e->ac_done = st != ADSBDB_BAD_JSON;
                e->has_ac = st == ADSBDB_OK;
                if (st == ADSBDB_BAD_JSON) {
                    e->retry_ms = now + FLIGHTS_LOOKUP_RETRY_MS;
                }
            }
            publish(f);
            return true;
        }
    }
    return false;
}

bool flights_fetch_run(void *user)
{
    flights_fetch_t *f = user;
    if (!f->have_place) {
        return true;
    }
    uint32_t now = now_ms(f);
    if (!f->pos_done || now - f->pos_ms >= FLIGHTS_POSITION_PERIOD_MS) {
        return run_positions(f, now);
    }
    (void)run_lookup(f, now);
    return true;
}
