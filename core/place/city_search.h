/* The city search as the UI uses it: start a search, keep drawing, pick the result up when it is ready. The
 * blocking geocode_search() runs on a task from the platform's runner, so a slow network never freezes the
 * screen. The UI task is the only caller of the functions below; only the worker touches the rest. Pure C. */
#ifndef CITY_SEARCH_H
#define CITY_SEARCH_H

#include <stdatomic.h>
#include <stddef.h>

#include "place/geocode.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    CITY_IDLE = 0,
    CITY_BUSY,        /* the worker is asking the service */
    CITY_DONE,        /* a result waits for city_search_take() */
    CITY_ABANDONED    /* discarded while busy; the worker is still running and ends it */
} city_state_t;

typedef struct {
    geocode_t              g;
    const hal_runner_t    *runner;
    char                   query[GEOCODE_QUERY_MAX + 1];
    place_info_t           results[GEOCODE_MAX_RESULTS];
    size_t                 count;
    geocode_status_t       status;
    _Atomic city_state_t   state;
} city_search_t;

/* `http` and `runner` must outlive `c`, and so must `c` while a search runs. `runner` may be nullptr. */
void city_search_init(city_search_t *c, const hal_http_t *http, const hal_runner_t *runner);

/* Begins a search for the typed text. False when one is still running or the text is empty. Returns at
 * once; without a runner (or when it cannot start a task) the search runs here and is done on return. */
bool city_search_start(city_search_t *c, const char *query);

city_state_t city_search_state(const city_search_t *c);

/* When a result is ready: copies up to `max` places out, sets `*count` and `*status`, goes back to idle and
 * returns true. False otherwise. */
bool city_search_take(city_search_t *c, place_info_t *out, size_t max, size_t *count, geocode_status_t *status);

/* The user left the screen: drop a waiting result, or let a running search end unseen. */
void city_search_discard(city_search_t *c);

#ifdef __cplusplus
}
#endif
#endif
