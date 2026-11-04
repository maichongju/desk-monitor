#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "place/city_search.h"
#include "hal_sim.h"

static struct {
    hal_http_result_t result;
    const char       *body;
    int               calls;
    char              url[GEOCODE_URL_MAX + 64];
} net;

static hal_http_result_t fake_get(void *ctx, const hal_http_req_t *req, hal_http_sink_t sink, void *user)
{
    (void)ctx;
    net.calls++;
    snprintf(net.url, sizeof net.url, "%s", req->url);
    if (net.result.err == HAL_HTTP_OK && !sink(user, net.body, strlen(net.body))) {
        return (hal_http_result_t){.err = HAL_HTTP_ERR_ABORTED};
    }
    return net.result;
}

/* A runner that holds the task until the test lets it run, like a real task that is still busy. */
static struct {
    hal_task_fn_t entry;
    void         *arg;
    bool          refuse;
} task;

static bool fake_spawn(void *ctx, const char *name, hal_task_fn_t entry, void *arg)
{
    (void)ctx;
    (void)name;
    if (task.refuse) {
        return false;
    }
    task.entry = entry;
    task.arg = arg;
    return true;
}

static void run_task(void)
{
    hal_task_fn_t e = task.entry;
    task.entry = nullptr;
    e(task.arg);
}

static const char REPLY[] =
    "{\"results\":[{\"name\":\"Toronto\",\"latitude\":43.7,\"longitude\":-79.4,\"admin1\":\"Ontario\","
    "\"country\":\"Canada\",\"country_code\":\"CA\"},{\"name\":\"S\xC3\xA3o Paulo\",\"latitude\":-23.5,"
    "\"longitude\":-46.6,\"admin1\":\"S\xC3\xA3o Paulo\",\"country\":\"Brazil\",\"country_code\":\"BR\"}]}";

int main(void)
{
    const hal_http_t http = {.get = fake_get};
    const hal_runner_t runner = {.spawn = fake_spawn};
    static city_search_t c;
    city_search_init(&c, &http, &runner);
    place_info_t r[GEOCODE_MAX_RESULTS];
    size_t n;
    geocode_status_t st;
    net.result = (hal_http_result_t){.err = HAL_HTTP_OK, .status = 200};
    net.body = REPLY;

    /* nothing to take, and bad text never starts */
    assert(city_search_state(&c) == CITY_IDLE && !city_search_take(&c, r, 3, &n, &st));
    assert(!city_search_start(&c, "   ") && !city_search_start(&c, nullptr) && net.calls == 0);

    /* a search on a task: busy until the task has run, then done once */
    assert(city_search_start(&c, "Tor"));
    assert(city_search_state(&c) == CITY_BUSY && net.calls == 0 && !city_search_take(&c, r, 3, &n, &st));
    assert(!city_search_start(&c, "Other"));   /* one at a time */
    run_task();
    assert(city_search_state(&c) == CITY_DONE && strstr(net.url, "name=Tor"));
    assert(city_search_take(&c, r, 3, &n, &st) && st == GEOCODE_OK && n == 2);
    assert(strcmp(r[0].place.name, "Toronto") == 0 && strcmp(r[1].place.name, "Sao Paulo") == 0);   /* folded to ASCII */
    assert(strcmp(r[1].region, "Sao Paulo") == 0);
    assert(city_search_state(&c) == CITY_IDLE && !city_search_take(&c, r, 3, &n, &st));

    /* room for fewer places than were found */
    assert(city_search_start(&c, "Tor"));
    run_task();
    assert(city_search_take(&c, r, 1, &n, &st) && n == 1);

    /* a result nobody picked up is replaced by the next search */
    assert(city_search_start(&c, "Tor"));
    run_task();
    assert(city_search_start(&c, "Rome") && city_search_state(&c) == CITY_BUSY);
    run_task();
    assert(strstr(net.url, "name=Rome") && city_search_take(&c, r, 3, &n, &st));

    /* failures come through as a status, with no places */
    net.result = (hal_http_result_t){.err = HAL_HTTP_ERR_NETWORK};
    assert(city_search_start(&c, "Tor"));
    run_task();
    assert(city_search_take(&c, r, 3, &n, &st) && st == GEOCODE_NETWORK && n == 0);
    net.result = (hal_http_result_t){.err = HAL_HTTP_OK, .status = 200};
    net.body = "{\"generationtime_ms\":0.1}";
    assert(city_search_start(&c, "Zzzz"));
    run_task();
    assert(city_search_take(&c, r, 3, &n, &st) && st == GEOCODE_NO_MATCH && n == 0);
    net.body = REPLY;

    /* leaving the screen: a waiting result is dropped */
    assert(city_search_start(&c, "Tor"));
    run_task();
    city_search_discard(&c);
    assert(city_search_state(&c) == CITY_IDLE && !city_search_take(&c, r, 3, &n, &st));

    /* leaving while it runs: no new search until the task has ended, and its result is not kept */
    assert(city_search_start(&c, "Tor"));
    city_search_discard(&c);
    assert(city_search_state(&c) == CITY_ABANDONED && !city_search_start(&c, "Again"));
    run_task();
    assert(city_search_state(&c) == CITY_IDLE && !city_search_take(&c, r, 3, &n, &st));
    assert(city_search_start(&c, "Again"));
    run_task();
    assert(city_search_take(&c, r, 3, &n, &st) && st == GEOCODE_OK);

    /* no task available (or no runner): the search runs inside start and is done on return */
    task.refuse = true;
    assert(city_search_start(&c, "Tor") && city_search_state(&c) == CITY_DONE);
    assert(city_search_take(&c, r, 3, &n, &st) && st == GEOCODE_OK && n == 2);
    static city_search_t bare;
    city_search_init(&bare, &http, nullptr);
    assert(city_search_start(&bare, "Tor") && city_search_take(&bare, r, 3, &n, &st) && n == 2);

    printf("test_city_search: ok\n");
    return 0;
}
