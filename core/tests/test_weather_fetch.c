#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "base/scheduler.h"
#include "weather/weather_fetch.h"

/* ---- fake network: the next reply, or a failure ---- */

static struct {
    hal_http_result_t result;
    const char       *body;
    const char       *air_body;    /* reply for the air quality URL; NULL = same as body */
    hal_http_result_t air_result;  /* its outcome when air_body is set */
    size_t            chunk;       /* bytes per sink call, 0 = all at once */
    int               calls;
    char              url[OPENMETEO_URL_MAX];
    void            (*on_get)(void);   /* runs inside a request: the UI changing something while the network is out */
    const place_t    *move_to;
    weather_fetch_t  *move_f;
} net;

static void move_place(void)
{
    weather_fetch_set_place(net.move_f, net.move_to);
}

static hal_http_result_t fake_get(void *ctx, const hal_http_req_t *req, hal_http_sink_t sink, void *user)
{
    (void)ctx;
    net.calls++;
    if (net.on_get != nullptr) {
        net.on_get();
    }
    bool air = strstr(req->url, "air-quality-api") != nullptr;
    if (!air) {
        snprintf(net.url, sizeof net.url, "%s", req->url);
    }
    hal_http_result_t result = air && net.air_body != nullptr ? net.air_result : net.result;
    const char *body = air && net.air_body != nullptr ? net.air_body : net.body;
    if (result.err == HAL_HTTP_OK || result.err == HAL_HTTP_ERR_STATUS) {
        size_t n = strlen(body), step = net.chunk ? net.chunk : n;
        for (size_t off = 0; off < n; off += step) {
            if (!sink(user, body + off, n - off < step ? n - off : step)) {
                return (hal_http_result_t){.err = HAL_HTTP_ERR_ABORTED};
            }
        }
    }
    return result;
}

static uint32_t fake_now;

static uint32_t clk_now(void *ctx)
{
    (void)ctx;
    return fake_now;
}

static const char GOOD[] =
    "{\"current\":{\"time\":\"2026-11-02T13:30\",\"temperature_2m\":18.0,\"apparent_temperature\":15.8,"
    "\"weather_code\":61,\"is_day\":1,\"wind_speed_10m\":12.1,\"wind_direction_10m\":209}}";

static const char AIR[] = "{\"current\":{\"time\":\"2026-11-02T13:30\",\"us_aqi\":57}}";

int main(void)
{
    const hal_http_t http = {.get = fake_get};
    const hal_clock_t clock = {.now_ms = clk_now};
    store_t store;
    weather_rec_t body;
    store_init(&store, nullptr);
    assert(store_bind(&store, STORE_WEATHER, &body, sizeof body, WEATHER_MAX_AGE_MS));

    static weather_fetch_t f;
    weather_fetch_init(&f, &http, &clock, &store, &PLACE_DEFAULT);

    /* nothing published before the first success */
    store_info_t info;
    assert(store_info(&store, STORE_WEATHER, 0, &info) && info.src == SRC_NONE);

    /* a good reply, delivered in small pieces, is parsed and published for Toronto */
    net.result = (hal_http_result_t){.err = HAL_HTTP_OK, .status = 200};
    net.body = GOOD;
    net.chunk = 17;
    fake_now = 1000;
    assert(net_succeeded(weather_fetch_run(&f)));
    assert(strstr(net.url, "latitude=43.7001&longitude=-79.4163"));
    weather_rec_t got;
    assert(store_read(&store, STORE_WEATHER, &got, sizeof got, 1000, &info));
    assert(info.src == SRC_LIVE && info.freshness == REC_FRESH);
    assert(strcmp(got.city, "Toronto") == 0 && got.temp.v == 180 && got.code.v == 61);

    /* a later failure keeps the last record, which ages into stale and then offline */
    net.result = (hal_http_result_t){.err = HAL_HTTP_ERR_NETWORK};
    fake_now = 1000 + WEATHER_FETCH_PERIOD_MS;
    assert(!net_succeeded(weather_fetch_run(&f)));
    assert(store_read(&store, STORE_WEATHER, &got, sizeof got, fake_now, &info));
    assert(got.temp.v == 180 && info.freshness == REC_FRESH);
    assert(store_read(&store, STORE_WEATHER, &got, sizeof got, 1000 + WEATHER_MAX_AGE_MS + 1, &info));
    assert(info.freshness == REC_STALE);
    assert(store_read(&store, STORE_WEATHER, &got, sizeof got, 1000 + 3 * WEATHER_MAX_AGE_MS + 1, &info));
    assert(info.freshness == REC_OFFLINE);

    /* timeout, server error, garbage, an API error and a reply that is too big each fail and publish nothing */
    uint16_t version = info.version;
    net.result = (hal_http_result_t){.err = HAL_HTTP_ERR_TIMEOUT};
    assert(!net_succeeded(weather_fetch_run(&f)));
    net.result = (hal_http_result_t){.err = HAL_HTTP_ERR_STATUS, .status = 429};
    net.body = "{\"error\":true,\"reason\":\"limit\"}";
    assert(!net_succeeded(weather_fetch_run(&f)));
    net.result = (hal_http_result_t){.err = HAL_HTTP_OK, .status = 200};
    net.body = "<html>captive portal</html>";
    assert(!net_succeeded(weather_fetch_run(&f)));
    net.body = "{\"error\":true,\"reason\":\"limit\"}";
    assert(!net_succeeded(weather_fetch_run(&f)));
    static char huge[OPENMETEO_REPLY_MAX + 100];
    memset(huge, ' ', sizeof huge - 1);
    net.body = huge;
    assert(!net_succeeded(weather_fetch_run(&f)) && f.overflow);
    assert(store_info(&store, STORE_WEATHER, fake_now, &info) && info.version == version);

    /* a new place is used by the next run */
    place_t paris = {.name = "Paris", .latitude = 48.8566, .longitude = 2.3522};
    weather_fetch_set_place(&f, &paris);
    net.body = GOOD;
    assert(net_succeeded(weather_fetch_run(&f)) && strstr(net.url, "latitude=48.8566&longitude=2.3522"));
    assert(store_read(&store, STORE_WEATHER, &got, sizeof got, fake_now, nullptr) && strcmp(got.city, "Paris") == 0);

    assert(!got.aqi.valid);   /* this fake serves the forecast to the air request too: no reading in it */

    /* the air quality comes from its own request and lands in the same record */
    net.air_body = AIR;
    net.air_result = (hal_http_result_t){.err = HAL_HTTP_OK, .status = 200};
    fake_now = 20000;
    assert(net_succeeded(weather_fetch_run(&f)));
    assert(store_read(&store, STORE_WEATHER, &got, sizeof got, 20000, nullptr) && got.aqi.valid && got.aqi.v == 57);

    /* a failing air request keeps the forecast and the last reading for a while, then drops it */
    net.air_result = (hal_http_result_t){.err = HAL_HTTP_ERR_TIMEOUT};
    fake_now = 30000;
    assert(net_succeeded(weather_fetch_run(&f)));
    assert(store_read(&store, STORE_WEATHER, &got, sizeof got, 30000, nullptr) && got.temp.v == 180 && got.aqi.v == 57);
    fake_now = 20000 + WEATHER_AQI_KEEP_MS + 1;
    assert(net_succeeded(weather_fetch_run(&f)));
    assert(store_read(&store, STORE_WEATHER, &got, sizeof got, fake_now, nullptr) && got.temp.v == 180 && !got.aqi.valid);

    /* a new place never inherits another place's reading */
    net.air_result = (hal_http_result_t){.err = HAL_HTTP_OK, .status = 200};
    fake_now = 20000 + WEATHER_AQI_KEEP_MS + 100;
    assert(net_succeeded(weather_fetch_run(&f)) && f.aqi.v == 57);
    net.air_result = (hal_http_result_t){.err = HAL_HTTP_ERR_NETWORK};
    place_t oslo = {.name = "Oslo", .latitude = 59.9139, .longitude = 10.7522};
    weather_fetch_set_place(&f, &oslo);
    fake_now = 20000 + WEATHER_AQI_KEEP_MS + 200;
    assert(net_succeeded(weather_fetch_run(&f)));
    assert(store_read(&store, STORE_WEATHER, &got, sizeof got, fake_now, nullptr) && !got.aqi.valid);
    net.air_body = nullptr;

    /* driven by the scheduler: runs at once, repeats every period, retries no sooner than one period after a failure (the back-off is shorter) */
    sched_t sched;
    sched_init(&sched, nullptr);
    net.calls = 0;
    int job = sched_add(&sched, &(sched_spec_t){.name = "weather", .run_net = weather_fetch_run, .user = &f,
                                                .period_ms = WEATHER_FETCH_PERIOD_MS}, 0);
    assert(job >= 0);
    (void)sched_step(&sched, 0);
    assert(net.calls == 2 && sched_failures(&sched, job) == 0);   /* forecast and air quality */
    (void)sched_step(&sched, WEATHER_FETCH_PERIOD_MS - 1);
    assert(net.calls == 2);
    net.result = (hal_http_result_t){.err = HAL_HTTP_ERR_TIMEOUT};
    (void)sched_step(&sched, WEATHER_FETCH_PERIOD_MS);
    assert(net.calls == 3 && sched_failures(&sched, job) == 1);   /* a failed forecast skips the air request */
    net_result_t last;
    assert(sched_last(&sched, job, &last) && last.status == NET_TIMEOUT);
    (void)sched_step(&sched, 2 * WEATHER_FETCH_PERIOD_MS - 1);
    assert(net.calls == 3);
    (void)sched_step(&sched, 2 * WEATHER_FETCH_PERIOD_MS);
    assert(net.calls == 4);

    /* no connection is reported as such and does not climb the back-off: the job looks again after its period */
    net.result = (hal_http_result_t){.err = HAL_HTTP_ERR_NETWORK};
    (void)sched_step(&sched, 3 * WEATHER_FETCH_PERIOD_MS);
    assert(net.calls == 5 && sched_failures(&sched, job) == 2);   /* unchanged: the two timeouts' count */
    assert(sched_last(&sched, job, &last) && last.status == NET_NO_CONNECTION);

    /* a place changed while the request was out: the answer is dropped, nothing is published, the run is cancelled */
    place_t rome = {.name = "Rome", .latitude = 41.9, .longitude = 12.5};
    net.result = (hal_http_result_t){.err = HAL_HTTP_OK, .status = 200};
    net.body = GOOD;
    net.on_get = move_place;
    net.move_to = &rome;
    net.move_f = &f;
    assert(store_info(&store, STORE_WEATHER, fake_now, &info));
    version = info.version;
    net_result_t cancelled = weather_fetch_run(&f);
    assert(cancelled.status == NET_CANCELLED);
    assert(store_info(&store, STORE_WEATHER, fake_now, &info) && info.version == version);
    net.on_get = nullptr;
    printf("test_weather_fetch: ok\n");
    return 0;
}
