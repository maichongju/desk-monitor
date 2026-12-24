/* The stocks job: keeps STORE_STOCKS up to date for the watchlist through the Yahoo provider. The
 * scheduler calls stocks_fetch_run() every STOCKS_RUN_PERIOD_MS; each call makes at most one request
 * (the symbol most overdue), so calls are spaced and the UI task is never held for a whole list. A
 * failed request returns false, which backs the job off; a reply that is about the symbol itself (not
 * found, no price) is not a network problem and does not. A failure that may be about one symbol (server
 * error, timeout, unusable reply) also makes that symbol wait, so the next run asks for another. Pure C; the network comes in through
 * hal_http_t, so tests use a fake. */
#ifndef STOCKS_FETCH_H
#define STOCKS_FETCH_H

#include <stddef.h>
#include <stdint.h>

#include "hal.h"
#include "base/net_status.h"
#include "base/store.h"
#include "stocks/stocks.h"
#include "stocks/yahoo.h"

#ifdef __cplusplus
extern "C" {
#endif

constexpr uint32_t STOCKS_RUN_PERIOD_MS = 1'000;             /* also the pace of the first fill of a list */
constexpr uint32_t STOCKS_YEAR_REFRESH_MS = 24 * 3600'000;   /* returns change once a day */
constexpr uint32_t STOCKS_HTTP_TIMEOUT_MS = 10'000;
constexpr uint32_t STOCKS_MAX_AGE_MS = 20 * 60'000;          /* bind STORE_STOCKS with this (refresh is 1, 5 or 15 min) */
constexpr uint32_t STOCKS_TRADING_REFRESH_MS = 60'000;       /* a stock whose market is not closed refreshes this often */
constexpr uint32_t STOCKS_REFRESH_DEFAULT_MS = 60'000;
/* A closed market is asked again when its next session starts, but never later than this: it must stay
 * below STOCKS_MAX_AGE_MS or the page would show the data as old. */
constexpr uint32_t STOCKS_CLOSED_MAX_MS = 15 * 60'000;
constexpr uint32_t STOCKS_FAILED_RETRY_MS = 60'000;          /* how long a symbol whose call failed waits */

typedef struct {
    const hal_http_t  *http;
    const hal_clock_t *clock;
    store_t           *store;
    const hal_lock_t  *lock;         /* set after init when the UI and a worker both use `f`; nullptr = one task. Guards the state below the reply buffer. */
    bool               extended;     /* pre-market, after hours and overnight switch */
    uint32_t           refresh_ms;
    stocks_rec_t       rec;          /* what was last published */
    struct {
        uint32_t day_ms, year_ms;    /* when each call last ran (success, or a reply or failure about the symbol) */
        uint32_t day_wait_ms, year_wait_ms;   /* how long after that the call is due again; chosen when it ran */
        bool     day_done, year_done;
    } slot[STOCKS_MAX];
    stock_history_t history[STOCKS_MAX];   /* by symbol, so selecting a stock again needs no new year call */
    char   focus[STOCK_SYMBOL_MAX];   /* the stock whose returns are wanted; empty = the first in the list */
    char   reply[YAHOO_REPLY_MAX];
    size_t len;
    bool   overflow;
} stocks_fetch_t;

/* Everything passed in must outlive `f`. */
void stocks_fetch_init(stocks_fetch_t *f, const hal_http_t *http, const hal_clock_t *clock, store_t *store);

/* Replaces the watchlist (at most STOCKS_MAX valid symbols; others are ignored). Entries that stay keep
 * their data; new ones show as loading until fetched. Publishes at once so the page follows the list. */
void stocks_fetch_set_list(stocks_fetch_t *f, const char *const *symbols, size_t count);

/* Order of calls: a symbol never fetched first (the focused one before the rest), then the day call most
 * overdue, then the year call. The returns (5D, 3M, YTD) come on demand, from one year call for the stock the page shows, and are kept
 * for the day. The daily closes of the same call are kept for each stock, and the
 * record carries those of the selected one. Call this when the selection changes. All the setters are safe to call from the UI while a worker runs
 * (give `lock` a mutex first): a symbol that leaves the list while its request is out is dropped when the answer arrives. */
void stocks_fetch_set_focus(stocks_fetch_t *f, const char *symbol);

/* Settings: the extended-hours switch and the refresh interval. Both make every symbol due again. */
void stocks_fetch_set_extended(stocks_fetch_t *f, bool extended);
void stocks_fetch_set_refresh(stocks_fetch_t *f, uint32_t refresh_ms);

/* A wish for fresh data: every symbol's day call is due again, and the year call of the focused one (its chart). The
 * pace stays one request a run. */
void stocks_fetch_force(stocks_fetch_t *f);

/* True while a call that is due at once (after stocks_fetch_force(), or for a new symbol) has not been answered. */
bool stocks_fetch_pending(stocks_fetch_t *f);

/* The session table of a market for the provider this build uses, for stocks_axis() and stocks_session_at(). */
const session_row_t *stocks_sessions(stock_market_t market, size_t *count);

/* The sessions the provider draws on the trend for a market, for stocks_axis(). */
uint8_t stocks_trend_sessions(stock_market_t market);

/* One run, for sched_spec_t.run_net with `user` = the stocks_fetch_t. NET_OK or NET_NOT_FOUND when the symbol asked about was
 * answered, whatever the answer; anything else is the network or the service. */
net_result_t stocks_fetch_run(void *user);

#ifdef __cplusplus
}
#endif
#endif
