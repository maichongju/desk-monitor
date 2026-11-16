#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "place/ipgeo.h"
#include "base/scheduler.h"

/* ---- fake network: the next reply, or a failure ---- */

static struct {
    hal_http_result_t result;
    const char       *body;
    size_t            chunk;   /* bytes per sink call, 0 = all at once */
    int               calls;
    char              url[256];
} net;

static hal_http_result_t fake_get(void *ctx, const hal_http_req_t *req, hal_http_sink_t sink, void *user)
{
    (void)ctx;
    net.calls++;
    snprintf(net.url, sizeof net.url, "%s", req->url);
    if (net.result.err == HAL_HTTP_OK) {
        size_t n = strlen(net.body), step = net.chunk ? net.chunk : n;
        for (size_t off = 0; off < n; off += step) {
            if (!sink(user, net.body + off, n - off < step ? n - off : step)) {
                return (hal_http_result_t){.err = HAL_HTTP_ERR_ABORTED};
            }
        }
    }
    return net.result;
}

static struct {
    int            calls;
    ipgeo_result_t last;
} seen;

static void on_place(void *user, const ipgeo_result_t *found)
{
    (void)user;
    seen.calls++;
    seen.last = *found;
}

static const char TORONTO[] =
    "{\"success\":true,\"country\":\"Canada\",\"country_code\":\"CA\",\"region\":\"Ontario\","
    "\"city\":\"Toronto\",\"latitude\":43.653661,\"longitude\":-79.382924}";

int main(void)
{
    /* parsing */
    ipgeo_result_t r;
    assert(ipgeo_parse(TORONTO, strlen(TORONTO), &r) == IPGEO_OK);
    assert(strcmp(r.place.name, "Toronto") == 0 && strcmp(r.region, "Ontario") == 0);
    assert(strcmp(r.country, "Canada") == 0 && strcmp(r.country_code, "CA") == 0);
    assert(r.place.latitude > 43.65 && r.place.latitude < 43.66 && r.place.longitude < -79.38);

    const char *no_city = "{\"success\":true,\"region\":\"Ontario\",\"country\":\"Canada\",\"latitude\":44,\"longitude\":-80}";
    assert(ipgeo_parse(no_city, strlen(no_city), &r) == IPGEO_OK && strcmp(r.place.name, "Ontario") == 0);
    const char *only_country = "{\"country\":\"Canada\",\"latitude\":56,\"longitude\":-106}";
    assert(ipgeo_parse(only_country, strlen(only_country), &r) == IPGEO_OK && strcmp(r.place.name, "Canada") == 0);

    const char *failed = "{\"success\":false,\"message\":\"Invalid IP address\"}";
    assert(ipgeo_parse(failed, strlen(failed), &r) == IPGEO_LOOKUP_FAILED && r.place.name[0] == '\0');
    assert(ipgeo_parse("<html>captive portal</html>", 27, &r) == IPGEO_BAD_JSON);
    assert(ipgeo_parse("", 0, &r) == IPGEO_BAD_JSON);
    const char *no_coords = "{\"success\":true,\"city\":\"Toronto\"}";
    assert(ipgeo_parse(no_coords, strlen(no_coords), &r) == IPGEO_NO_PLACE);
    const char *null_island = "{\"success\":true,\"city\":\"Nowhere\",\"latitude\":0,\"longitude\":0}";
    assert(ipgeo_parse(null_island, strlen(null_island), &r) == IPGEO_NO_PLACE);
    const char *off_globe = "{\"success\":true,\"city\":\"X\",\"latitude\":91.5,\"longitude\":10}";
    assert(ipgeo_parse(off_globe, strlen(off_globe), &r) == IPGEO_NO_PLACE);
    const char *nameless = "{\"success\":true,\"latitude\":10,\"longitude\":10}";
    assert(ipgeo_parse(nameless, strlen(nameless), &r) == IPGEO_NO_PLACE);

    /* the job: a good reply in small pieces reports the place once */
    const hal_http_t http = {.get = fake_get};
    static ipgeo_t g;
    ipgeo_init(&g, &http, on_place, nullptr);
    net.result = (hal_http_result_t){.err = HAL_HTTP_OK, .status = 200};
    net.body = TORONTO;
    net.chunk = 13;
    assert(net_succeeded(ipgeo_run(&g)));
    assert(strstr(net.url, "https://ipwho.is/") == net.url);
    assert(seen.calls == 1 && strcmp(seen.last.place.name, "Toronto") == 0);

    /* the same place again is a success without a second report */
    assert(net_succeeded(ipgeo_run(&g)) && seen.calls == 1);

    /* a different place is reported again */
    net.body = "{\"success\":true,\"city\":\"Paris\",\"country\":\"France\",\"country_code\":\"FR\","
               "\"latitude\":48.8566,\"longitude\":2.3522}";
    assert(net_succeeded(ipgeo_run(&g)) && seen.calls == 2 && strcmp(seen.last.country_code, "FR") == 0);

    /* failures report nothing and keep the last place */
    net.result = (hal_http_result_t){.err = HAL_HTTP_ERR_NETWORK};
    assert(!net_succeeded(ipgeo_run(&g)));
    net.result = (hal_http_result_t){.err = HAL_HTTP_ERR_TIMEOUT};
    assert(!net_succeeded(ipgeo_run(&g)));
    net.result = (hal_http_result_t){.err = HAL_HTTP_ERR_STATUS, .status = 429};
    assert(!net_succeeded(ipgeo_run(&g)));
    net.result = (hal_http_result_t){.err = HAL_HTTP_OK, .status = 200};
    net.body = "<html>captive portal</html>";
    assert(!net_succeeded(ipgeo_run(&g)));
    net.body = failed;
    assert(!net_succeeded(ipgeo_run(&g)));
    static char huge[IPGEO_REPLY_MAX + 100];
    memset(huge, ' ', sizeof huge - 1);
    net.body = huge;
    assert(!net_succeeded(ipgeo_run(&g)) && g.overflow);
    assert(seen.calls == 2 && strcmp(g.last.place.name, "Paris") == 0);

    /* no callback is fine */
    ipgeo_t quiet;
    ipgeo_init(&quiet, &http, nullptr, nullptr);
    net.body = TORONTO;
    assert(net_succeeded(ipgeo_run(&quiet)));

    /* driven by the scheduler: runs at once, then once a day; a Wi-Fi join triggers it early */
    sched_t sched;
    sched_init(&sched, nullptr);
    ipgeo_t job_state;
    ipgeo_init(&job_state, &http, nullptr, nullptr);
    net.calls = 0;
    int job = sched_add(&sched, &(sched_spec_t){.name = "ipgeo", .run_net = ipgeo_run, .user = &job_state,
                                                .period_ms = IPGEO_FETCH_PERIOD_MS}, 0);
    assert(job >= 0);
    (void)sched_step(&sched, 0);
    assert(net.calls == 1);
    (void)sched_step(&sched, IPGEO_FETCH_PERIOD_MS - 1);
    assert(net.calls == 1);
    assert(sched_trigger(&sched, job, 5000));
    (void)sched_step(&sched, 5000);
    assert(net.calls == 2);
    return 0;
}
