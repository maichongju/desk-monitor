#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "flights/flights_fetch.h"

/* ---- fake network: replies by URL ---- */

static struct {
    hal_http_result_t result;      /* what every call answers when `err` is set */
    bool              fail_all;    /* every request fails with `result` */
    bool              fail_db;     /* adsbdb requests fail, adsb.fi answers */
    int               calls;
    char              urls[64][128];
    bool              honest_agent;
    void            (*on_get)(void);   /* runs inside a request */
} net;

static flights_fetch_t f;

static void move_home(void)
{
    flights_fetch_set_place(&f, 51.5, -0.12);
}

static void change_radius(void)
{
    flights_fetch_set_radius(&f, 120);
}

/* Three aircraft, nearest first: ACA854 (9.2 nm), CGLVK (12 nm, private), BAW5CA (19 nm). */
static const char POSITIONS[] =
    "{\"ac\":["
    "{\"hex\":\"c0123a\",\"flight\":\"ACA854  \",\"r\":\"C-FIVQ\",\"t\":\"B77W\",\"alt_baro\":14200,\"gs\":372,\"track\":55,\"baro_rate\":2100,\"dst\":9.2,\"dir\":300},"
    "{\"hex\":\"c0aaaa\",\"flight\":\"CGLVK   \",\"r\":\"C-GLVK\",\"t\":\"C172\",\"alt_baro\":3200,\"gs\":98,\"dst\":12.0,\"dir\":215},"
    "{\"hex\":\"400fbb\",\"flight\":\"BAW5CA  \",\"t\":\"A35K\",\"alt_baro\":21000,\"gs\":410,\"track\":40,\"dst\":19.0,\"dir\":305}"
    "],\"msg\":\"No error\",\"total\":3}";

static const char ROUTE_ACA[] =
    "{\"response\":{\"flightroute\":{\"airline\":{\"name\":\"Air Canada\"},"
    "\"origin\":{\"iata_code\":\"YYZ\",\"municipality\":\"Toronto\"},\"destination\":{\"iata_code\":\"LHR\",\"municipality\":\"London\"}}}}";
static const char ROUTE_BAW[] =
    "{\"response\":{\"flightroute\":{\"airline\":{\"name\":\"British Airways\"},"
    "\"origin\":{\"iata_code\":\"YYZ\",\"municipality\":\"Toronto\"},\"destination\":{\"iata_code\":\"LHR\",\"municipality\":\"London\"}}}}";
static const char UNKNOWN[] = "{\"response\":\"unknown callsign\"}";
static const char AC_ACA[] =
    "{\"response\":{\"aircraft\":{\"type\":\"777 300ER\",\"manufacturer\":\"Boeing\",\"registration\":\"C-FIVQ\",\"registered_owner\":\"Air Canada\"}}}";
static const char AC_PRIVATE[] =
    "{\"response\":{\"aircraft\":{\"type\":\"172S Skyhawk\",\"manufacturer\":\"Cessna\",\"registration\":\"C-GLVK\",\"registered_owner\":\"Flying Club\"}}}";
static const char AC_BAW[] =
    "{\"response\":{\"aircraft\":{\"type\":\"A350 1000\",\"manufacturer\":\"Airbus\",\"registration\":\"G-XWBK\",\"registered_owner\":\"British Airways\"}}}";

static const char *reply_for(const char *url)
{
    if (strstr(url, "adsb.fi")) return POSITIONS;
    if (strstr(url, "/callsign/ACA854")) return ROUTE_ACA;
    if (strstr(url, "/callsign/BAW5CA")) return ROUTE_BAW;
    if (strstr(url, "/callsign/")) return UNKNOWN;
    if (strstr(url, "/aircraft/C0123A")) return AC_ACA;
    if (strstr(url, "/aircraft/C0AAAA")) return AC_PRIVATE;
    if (strstr(url, "/aircraft/400FBB")) return AC_BAW;
    return "{\"response\":\"unknown aircraft\"}";
}

static hal_http_result_t fake_get(void *ctx, const hal_http_req_t *req, hal_http_sink_t sink, void *user)
{
    (void)ctx;
    if (net.calls < 64) {
        snprintf(net.urls[net.calls], sizeof net.urls[0], "%s", req->url);
    }
    net.calls++;
    if (net.on_get != nullptr) {
        net.on_get();
    }
    net.honest_agent = req->headers != nullptr && req->headers[0] != nullptr &&
                       strncmp(req->headers[0], "User-Agent: SmartDashboard", 26) == 0 &&
                       strstr(req->headers[0], "Mozilla") == nullptr;
    bool db = strstr(req->url, "adsbdb") != nullptr;
    if (net.fail_all || (net.fail_db && db)) {
        return net.result;
    }
    const char *body = reply_for(req->url);
    /* a callsign adsbdb does not know answers 404 with a message, as the real service does */
    int status = strcmp(body, UNKNOWN) == 0 ? 404 : 200;
    if (status == 404) {
        return (hal_http_result_t){.err = HAL_HTTP_ERR_STATUS, .status = 404};
    }
    if (!sink(user, body, strlen(body))) {
        return (hal_http_result_t){.err = HAL_HTTP_ERR_ABORTED};
    }
    return (hal_http_result_t){.err = HAL_HTTP_OK, .status = 200};
}

static uint32_t fake_now;

static uint32_t clk_now(void *ctx)
{
    (void)ctx;
    return fake_now;
}

static void clk_sleep(void *ctx, uint32_t ms)
{
    (void)ctx;
    fake_now += ms;
}

static const hal_clock_t clock_ = {.now_ms = clk_now, .sleep_ms = clk_sleep};
static const hal_http_t http_ = {.get = fake_get};

static store_t store;
static flights_rec_t body;

static flights_rec_t published(void)
{
    flights_rec_t r;
    assert(store_read(&store, STORE_FLIGHTS, &r, sizeof r, fake_now, nullptr));
    return r;
}

static void reset(void)
{
    memset(&net, 0, sizeof net);
    net.result = (hal_http_result_t){.err = HAL_HTTP_ERR_NETWORK};
    fake_now = 1'000;
    store_init(&store, nullptr);
    assert(store_bind(&store, STORE_FLIGHTS, &body, sizeof body, FLIGHTS_MAX_AGE_MS));
    flights_fetch_init(&f, &http_, &clock_, &store);
}

static void step(uint32_t ms)
{
    fake_now += ms;
}

int main(void)
{
    /* ---- nothing is asked until a place is set ---- */
    reset();
    assert(net_succeeded(flights_fetch_run(&f)));
    assert(net.calls == 0);
    assert(!store_read(&store, STORE_FLIGHTS, &body, sizeof body, fake_now, nullptr));

    /* ---- first run: the positions, from the point and radius, with an honest client name ---- */
    flights_fetch_set_place(&f, 43.7001, -79.4163);
    assert(net_succeeded(flights_fetch_run(&f)));
    assert(net.calls == 1);
    assert(strcmp(net.urls[0], "https://opendata.adsb.fi/api/v3/lat/43.7001/lon/-79.4163/dist/50") == 0);
    assert(net.honest_agent);
    flights_rec_t r = published();
    assert(r.count == 3 && r.radius_nm == 50);
    assert(strcmp(r.f[0].callsign, "ACA854") == 0 && strcmp(r.f[1].callsign, "CGLVK") == 0 && strcmp(r.f[2].callsign, "BAW5CA") == 0);
    assert(r.f[0].dist_dnm == 92 && r.f[0].heading == 55 && r.f[0].vrate_fpm == 2100);
    assert(r.f[0].from[0] == '\0');                       /* nothing looked up yet: no route, no airline */
    assert(strcmp(r.f[0].type, "B77W") == 0);             /* the type code stands in for the name */

    /* ---- the next runs look things up, one request each: routes nearest first, then types ---- */
    step(1'000);
    assert(net_succeeded(flights_fetch_run(&f)) && net.calls == 2);
    assert(strstr(net.urls[1], "/callsign/ACA854"));
    r = published();
    assert(strcmp(r.f[0].from, "YYZ") == 0 && strcmp(r.f[0].to, "LHR") == 0);
    assert(strcmp(r.f[0].airline, "Air Canada") == 0);
    assert(strcmp(r.f[0].to_city, "London") == 0);

    step(1'000);
    assert(net_succeeded(flights_fetch_run(&f)) && net.calls == 3);
    assert(strstr(net.urls[2], "/callsign/CGLVK"));       /* unknown: a 404 is an answer, not a failure */
    r = published();
    assert(r.f[1].from[0] == '\0');

    step(1'000);
    assert(net_succeeded(flights_fetch_run(&f)) && strstr(net.urls[3], "/callsign/BAW5CA"));
    step(1'000);
    assert(net_succeeded(flights_fetch_run(&f)) && strstr(net.urls[4], "/aircraft/C0123A"));
    step(1'000);
    assert(net_succeeded(flights_fetch_run(&f)) && strstr(net.urls[5], "/aircraft/C0AAAA"));
    step(1'000);
    assert(net_succeeded(flights_fetch_run(&f)) && strstr(net.urls[6], "/aircraft/400FBB"));
    r = published();
    assert(strcmp(r.f[0].type, "Boeing 777-300ER") == 0);
    assert(strcmp(r.f[2].type, "Airbus A350-1000") == 0);
    assert(strcmp(r.f[2].reg, "G-XWBK") == 0);            /* the registration the feed did not have */
    assert(strcmp(r.f[1].airline, "Flying Club") == 0);   /* no route: the owner stands in for the airline */
    assert(strcmp(r.f[1].type, "Cessna 172S Skyhawk") == 0);

    /* ---- everything is known: nothing more is asked until the positions are due again ---- */
    int calls = net.calls;
    step(1'000);
    assert(net_succeeded(flights_fetch_run(&f)) && net.calls == calls);

    /* ---- the positions come again after the period; the cache keeps the details, so only one request ---- */
    step(FLIGHTS_POSITION_PERIOD_MS);
    assert(net_succeeded(flights_fetch_run(&f)) && net.calls == calls + 1 && strstr(net.urls[calls], "adsb.fi"));
    r = published();
    assert(strcmp(r.f[0].airline, "Air Canada") == 0 && strcmp(r.f[0].type, "Boeing 777-300ER") == 0);
    for (int i = 0; i < 5; i++) {   /* and no lookups repeat */
        step(1'000);
        assert(net_succeeded(flights_fetch_run(&f)));
    }
    assert(net.calls == calls + 1);

    /* ---- a failed lookup reports why; the plane waits, the other planes and the positions go on ---- */
    reset();
    flights_fetch_set_place(&f, 43.7001, -79.4163);
    assert(net_succeeded(flights_fetch_run(&f)));                         /* positions fine */
    net.fail_db = true;
    step(1'000);
    net_result_t failed = flights_fetch_run(&f);                          /* the lookup fails: and says why */
    assert(!net_succeeded(failed) && failed.status == NET_NO_CONNECTION);
    int after_fail = net.calls;
    step(1'000);
    assert(!net_succeeded(flights_fetch_run(&f)) && net.calls == after_fail + 1);   /* another plane is tried, not the same one (and fails too) */
    assert(strstr(net.urls[after_fail], "/callsign/CGLVK"));
    step(FLIGHTS_POSITION_PERIOD_MS);
    assert(net_succeeded(flights_fetch_run(&f)) && strstr(net.urls[net.calls - 1], "adsb.fi"));   /* the positions still refresh */
    net.fail_db = false;
    step(FLIGHTS_LOOKUP_RETRY_MS);                          /* after the wait the first plane is asked again */
    int before = net.calls;
    assert(net_succeeded(flights_fetch_run(&f)));                          /* positions due again first */
    step(1'000);
    assert(net_succeeded(flights_fetch_run(&f)));
    assert(net.calls > before);
    r = published();
    assert(strcmp(r.f[0].airline, "Air Canada") == 0);

    /* ---- a failed position request fails the job (the scheduler backs it off) and keeps what is on screen ---- */
    reset();
    flights_fetch_set_place(&f, 43.7001, -79.4163);
    assert(net_succeeded(flights_fetch_run(&f)));
    flights_rec_t before_fail = published();
    net.fail_all = true;
    step(FLIGHTS_POSITION_PERIOD_MS);
    assert(!net_succeeded(flights_fetch_run(&f)));
    flights_rec_t kept;
    assert(store_read(&store, STORE_FLIGHTS, &kept, sizeof kept, fake_now, nullptr));
    assert(kept.count == before_fail.count);
    net.fail_all = false;
    assert(net_succeeded(flights_fetch_run(&f)));                          /* tries again at once when the scheduler lets it */

    /* ---- a new home point asks for the positions at once, even before the period is up ---- */
    reset();
    flights_fetch_set_place(&f, 43.7001, -79.4163);
    assert(net_succeeded(flights_fetch_run(&f)));
    int c = net.calls;
    step(1'000);
    flights_fetch_set_place(&f, 51.5, -0.12);
    assert(net_succeeded(flights_fetch_run(&f)) && net.calls == c + 1);
    assert(strstr(net.urls[c], "lat/51.5000/lon/-0.1200"));
    flights_fetch_set_place(&f, 51.5, -0.12);               /* the same point again changes nothing */
    step(1'000);
    assert(net_succeeded(flights_fetch_run(&f)));
    assert(!strstr(net.urls[net.calls - 1], "adsb.fi"));

    /* ---- but never twice within a second, or the service refuses ---- */
    reset();
    flights_fetch_set_place(&f, 43.7001, -79.4163);
    assert(flights_positions_run(&f).status == NET_OK);
    uint32_t first = fake_now;
    flights_fetch_set_place(&f, 51.5, -0.12);
    assert(flights_positions_run(&f).status == NET_OK && fake_now - first == FLIGHTS_POSITION_GAP_MS);
    first = fake_now;
    step(FLIGHTS_POSITION_PERIOD_MS);
    assert(flights_positions_run(&f).status == NET_OK && fake_now - first == FLIGHTS_POSITION_PERIOD_MS);

    /* ---- a new radius asks for the positions at once, with the radius in the query ---- */
    reset();
    flights_fetch_set_place(&f, 43.7001, -79.4163);
    flights_fetch_set_radius(&f, 25);
    assert(net_succeeded(flights_fetch_run(&f)));
    assert(strstr(net.urls[0], "/lon/-79.4163/dist/25"));
    assert(published().radius_nm == 25);
    step(1'000);
    flights_fetch_set_radius(&f, 108);
    assert(net_succeeded(flights_fetch_run(&f)) && strstr(net.urls[net.calls - 1], "/lon/-79.4163/dist/108"));
    assert(published().radius_nm == 108);
    c = net.calls;
    flights_fetch_set_radius(&f, 108);                      /* the same radius changes nothing */
    flights_fetch_set_radius(&f, 3);                        /* out of range: ignored */
    flights_fetch_set_radius(&f, 400);
    step(1'000);
    assert(net_succeeded(flights_fetch_run(&f)));
    assert(!strstr(net.urls[net.calls - 1], "adsb.fi") || net.calls == c);

    /* ---- the cache drops the least recently seen plane, not a shown one ---- */
    reset();
    flights_fetch_set_place(&f, 43.7001, -79.4163);
    assert(net_succeeded(flights_fetch_run(&f)));
    for (int i = 0; i < FLIGHTS_CACHE_SIZE + 5; i++) {      /* many other aircraft pass through the cache */
        char hex[7];
        snprintf(hex, sizeof hex, "%06X", 0x100000 + i);
        step(10);
        flights_cache_t *e = nullptr;
        for (int k = 0; k < FLIGHTS_CACHE_SIZE; k++) {
            if (!f.cache[k].used) {
                e = &f.cache[k];
                break;
            }
        }
        if (e != nullptr) {
            e->used = true;
            snprintf(e->hex, sizeof e->hex, "%s", hex);
            e->seen_ms = fake_now;
        }
    }
    step(FLIGHTS_POSITION_PERIOD_MS);
    assert(net_succeeded(flights_fetch_run(&f)));                          /* positions again: the three planes are cached again */
    r = published();
    assert(r.count == 3);

    /* ---- the two jobs on their own: positions always ask, details never ask for positions ---- */
    reset();
    flights_fetch_set_place(&f, 43.7001, -79.4163);
    net_result_t pr = flights_positions_run(&f);
    assert(pr.status == NET_OK && pr.http_code == 200 && net.calls == 1);
    step(10);
    pr = flights_positions_run(&f);                         /* not gated by the period: the scheduler owns the timing */
    assert(pr.status == NET_OK && net.calls == 2 && strstr(net.urls[1], "adsb.fi"));
    for (int i = 0; i < 6; i++) {
        net_result_t dr = flights_details_run(&f);
        assert(dr.status == NET_OK || dr.status == NET_NOT_FOUND);
        assert(!strstr(net.urls[net.calls - 1], "adsb.fi") || i == 6);
    }
    assert(strstr(net.urls[net.calls - 1], "/aircraft/400FBB"));   /* all three routes and types done in six runs */
    assert(flights_details_run(&f).status == NET_OK && net.calls == 8);   /* nothing left: no request */

    /* an unknown callsign is a 404: a status of its own, not a failure */
    reset();
    flights_fetch_set_place(&f, 43.7001, -79.4163);
    assert(flights_positions_run(&f).status == NET_OK);
    assert(flights_details_run(&f).status == NET_OK);       /* ACA854 */
    net_result_t nf = flights_details_run(&f);              /* CGLVK: the fake answers 404 */
    assert(nf.status == NET_NOT_FOUND && nf.http_code == 404 && net_succeeded(nf));

    /* the details job's failure carries its own status; positions fail with theirs */
    reset();
    flights_fetch_set_place(&f, 43.7001, -79.4163);
    net.fail_all = true;
    net.result = (hal_http_result_t){.err = HAL_HTTP_ERR_STATUS, .status = 429, .retry_after_ms = 90'000};
    net_result_t limited = flights_positions_run(&f);
    assert(limited.status == NET_RATE_LIMITED && limited.retry_after_ms == 90'000);
    net.fail_all = false;
    assert(flights_positions_run(&f).status == NET_OK);
    net.fail_db = true;
    net.result = (hal_http_result_t){.err = HAL_HTTP_ERR_STATUS, .status = 429, .retry_after_ms = 90'000};
    assert(flights_details_run(&f).status == NET_RATE_LIMITED);
    int waiting = net.calls;
    step(FLIGHTS_LOOKUP_RETRY_MS - 1);
    assert(flights_details_run(&f).status != NET_RATE_LIMITED || net.calls > waiting);   /* the next plane, not the limited one */
    net.fail_db = false;

    /* ---- the home point moves while the positions are on the wire: the old answer is dropped ---- */
    reset();
    flights_fetch_set_place(&f, 43.7001, -79.4163);
    assert(flights_positions_run(&f).status == NET_OK);
    flights_rec_t shown = published();
    step(FLIGHTS_POSITION_PERIOD_MS);
    net.on_get = move_home;
    net_result_t dropped = flights_positions_run(&f);
    net.on_get = nullptr;
    assert(dropped.status == NET_CANCELLED);
    flights_rec_t same = published();
    assert(same.count == shown.count && same.radius_nm == shown.radius_nm);   /* nothing published for the old point */
    assert(flights_positions_run(&f).status == NET_OK);     /* the next run asks around the new point */
    assert(strstr(net.urls[net.calls - 1], "lat/51.5000/lon/-0.1200"));

    /* the same for the radius */
    reset();
    flights_fetch_set_place(&f, 43.7001, -79.4163);
    net.on_get = change_radius;
    assert(flights_positions_run(&f).status == NET_CANCELLED);
    net.on_get = nullptr;
    assert(!store_read(&store, STORE_FLIGHTS, &body, sizeof body, fake_now, nullptr));   /* nothing was ever published */

    /* the setters say whether anything changed, so the caller knows to trigger the positions job */
    reset();
    assert(flights_fetch_set_place(&f, 43.7001, -79.4163) && !flights_fetch_set_place(&f, 43.7001, -79.4163));
    assert(flights_fetch_set_radius(&f, 30) && !flights_fetch_set_radius(&f, 30) && !flights_fetch_set_radius(&f, 3));

    printf("flights_fetch ok\n");
    return 0;
}
