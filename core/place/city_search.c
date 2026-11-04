#include "place/city_search.h"

#include <stdio.h>
#include <string.h>

/* Runs on the worker. Everything it writes is published by the final state change. */
static void worker(void *arg)
{
    city_search_t *c = arg;
    c->status = geocode_search(&c->g, c->query, c->results, GEOCODE_MAX_RESULTS, &c->count);
    city_state_t expected = CITY_BUSY;
    if (!atomic_compare_exchange_strong(&c->state, &expected, CITY_DONE)) {
        atomic_store(&c->state, CITY_IDLE);   /* abandoned while it ran: nobody wants the result */
    }
}

void city_search_init(city_search_t *c, const hal_http_t *http, const hal_runner_t *runner)
{
    memset(c, 0, sizeof *c);
    geocode_init(&c->g, http);
    c->runner = runner;
    atomic_init(&c->state, CITY_IDLE);
}

bool city_search_start(city_search_t *c, const char *query)
{
    city_state_t s = atomic_load(&c->state);
    if (s == CITY_BUSY || s == CITY_ABANDONED || query == nullptr) {
        return false;
    }
    char url[GEOCODE_URL_MAX];
    if (geocode_url(url, sizeof url, query) == 0) {
        return false;   /* nothing but spaces */
    }
    snprintf(c->query, sizeof c->query, "%s", query);
    c->count = 0;
    atomic_store(&c->state, CITY_BUSY);
    if (c->runner == nullptr || c->runner->spawn == nullptr || !c->runner->spawn(c->runner->ctx, "city", worker, c)) {
        worker(c);   /* no task available: block here rather than not search at all */
    }
    return true;
}

city_state_t city_search_state(const city_search_t *c)
{
    return atomic_load(&c->state);
}

bool city_search_take(city_search_t *c, place_info_t *out, size_t max, size_t *count, geocode_status_t *status)
{
    if (atomic_load(&c->state) != CITY_DONE) {
        return false;
    }
    size_t n = c->count < max ? c->count : max;
    memcpy(out, c->results, n * sizeof *out);
    *count = n;
    *status = c->status;
    atomic_store(&c->state, CITY_IDLE);
    return true;
}

void city_search_discard(city_search_t *c)
{
    city_state_t expected = CITY_BUSY;
    if (atomic_compare_exchange_strong(&c->state, &expected, CITY_ABANDONED)) {
        return;
    }
    expected = CITY_DONE;
    (void)atomic_compare_exchange_strong(&c->state, &expected, CITY_IDLE);
}
