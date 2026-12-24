/* Finding a stock to add to the watchlist (docs/v2-guide.md, section 7, "The Stocks page"): the user types a few letters
 * and Yahoo's symbol search gives up to four matches, or types a whole ticker and one chart call checks it.
 * Only symbols this build can show are kept: US listings and Toronto (".TO"). The blocking calls run on a
 * task from the platform's runner (stock_search_t), so a slow network never freezes the screen. The UI task
 * is the only caller of the stock_search_* functions; only the worker touches the rest. Pure C. */
#ifndef STOCK_SEARCH_H
#define STOCK_SEARCH_H

#include <stdatomic.h>
#include <stddef.h>

#include "hal.h"
#include "stocks/stocks.h"

#ifdef __cplusplus
extern "C" {
#endif

constexpr size_t   STOCK_SEARCH_MAX = 4;             /* matches shown in the row above the keyboard */
constexpr size_t   STOCK_SEARCH_QUERY_MAX = 32;      /* bytes of typed text that are searched */
constexpr size_t   STOCK_SEARCH_URL_MAX = 224;   /* holds the URL for a maximal, fully encoded query */
constexpr size_t   STOCK_SEARCH_REPLY_MAX = 16 * 1024;   /* ten quotes are about 5 KB; a one-day chart call about 1.5 KB */
constexpr uint32_t STOCK_SEARCH_HTTP_TIMEOUT_MS = 10'000;

typedef struct {
    char symbol[STOCK_SYMBOL_MAX];
    char name[STOCK_NAME_MAX];
} stock_match_t;

typedef enum {
    STOCK_SEARCH_OK = 0,
    STOCK_SEARCH_NO_MATCH,    /* the service answered with nothing this build can show */
    STOCK_SEARCH_BAD_QUERY,   /* empty, or not a symbol when a symbol was needed */
    STOCK_SEARCH_NETWORK,     /* no connection, timeout or server error: the typed text is kept for a retry */
    STOCK_SEARCH_BAD_REPLY    /* not JSON, an API error or too big */
} stock_search_status_t;

/* The search URL for the typed text: trimmed, cut to STOCK_SEARCH_QUERY_MAX bytes and percent-encoded.
 * Returns the length, or 0 when the text is empty after trimming or the URL does not fit in `cap`. */
size_t stock_search_url(char *buf, size_t cap, const char *query);

/* Reads a search reply into at most `max` matches, best first. Only equities and ETFs with a valid symbol
 * on a market this build supports are kept; names are folded to ASCII. */
stock_search_status_t stock_search_parse(const char *text, size_t len, stock_match_t *out, size_t max, size_t *count);

/* Reads a one-day chart reply for `symbol` as a check that the symbol exists and has a price: fills `out`
 * with the symbol as given and the company name. NO_MATCH for an error reply or a reply without a price. */
stock_search_status_t stock_search_parse_check(const char *text, size_t len, const char *symbol, stock_match_t *out);

typedef struct {
    const hal_http_t *http;
    char              reply[STOCK_SEARCH_REPLY_MAX];
    size_t            len;
    bool              overflow;
} stock_search_net_t;

/* Blocking: ask the service. They never log, because they may run on a worker task while the logger is in
 * use elsewhere. `count` is the number of matches stored. */
stock_search_status_t stock_search_find(stock_search_net_t *n, const char *query, stock_match_t *out, size_t max,
                                        size_t *count);
stock_search_status_t stock_search_check(stock_search_net_t *n, const char *symbol, stock_match_t *out);

typedef enum {
    STOCK_SEARCH_IDLE = 0,
    STOCK_SEARCH_BUSY,        /* the worker is asking the service */
    STOCK_SEARCH_DONE,        /* a result waits for stock_search_take() */
    STOCK_SEARCH_ABANDONED    /* discarded while busy; the worker is still running and ends it */
} stock_search_state_t;

typedef struct {
    stock_search_net_t          net;
    const hal_runner_t         *runner;
    char                        query[STOCK_SEARCH_QUERY_MAX + 1];
    bool                        check;      /* the job is an exact-ticker check, not a search */
    stock_match_t               results[STOCK_SEARCH_MAX];
    size_t                      count;
    stock_search_status_t       status;
    _Atomic stock_search_state_t state;
} stock_search_t;

/* `http` and `runner` must outlive `s`, and so must `s` while a job runs. `runner` may be nullptr. */
void stock_search_init(stock_search_t *s, const hal_http_t *http, const hal_runner_t *runner);

/* Begins a search (`check` false) or a check of an exact ticker (`check` true). False when one is still
 * running or the text is empty (or, for a check, not a valid symbol). Returns at once; without a runner (or
 * when it cannot start a task) the job runs here and is done on return. */
bool stock_search_start(stock_search_t *s, const char *text, bool check);

stock_search_state_t stock_search_state(const stock_search_t *s);

/* When a result is ready: copies up to `max` matches out, sets `*count`, `*status` and `*was_check`, goes back
 * to idle and returns true. False otherwise. */
bool stock_search_take(stock_search_t *s, stock_match_t *out, size_t max, size_t *count, stock_search_status_t *status,
                       bool *was_check);

/* The user left the screen or typed on: drop a waiting result, or let a running job end unseen. */
void stock_search_discard(stock_search_t *s);

#ifdef __cplusplus
}
#endif
#endif
