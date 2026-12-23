/* Yahoo chart endpoint as a stock provider: the request URLs, the capability and session declaration,
 * and the parsers that turn a reply into a stock_t (design.md "Stock providers"). No network here; the
 * HAL fetches and stocks_fetch ties the two together. Pure C, no LVGL, no platform headers.
 *
 * Two calls per stock: the day (5-minute points with pre and post, the quote, the ranges) and, once a
 * day, the year of daily closes that gives the 5D, 3M and YTD returns and yesterday's change. */
#ifndef YAHOO_H
#define YAHOO_H

#include <stddef.h>
#include <stdint.h>

#include "stocks/stocks.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The day reply is about 13 KB and the year about 28 KB; one buffer serves both. */
constexpr size_t YAHOO_REPLY_MAX = 40 * 1024;
constexpr size_t YAHOO_URL_MAX = 192;

/* What the provider can do for a market (design.md capability table). */
typedef struct {
    bool extended_hours;   /* a price in pre-market and after hours */
    bool overnight;        /* a live price overnight, without a series */
    bool intraday_series;
    bool returns;
} yahoo_caps_t;

yahoo_caps_t yahoo_caps(stock_market_t market);

/* Session table of a market: the market's own session times, for stocks_session_at(). */
const session_row_t *yahoo_sessions(stock_market_t market, size_t *count);

/* The sessions this provider draws on the trend for a market (see STOCK_SESSION_BIT). Yahoo has history
 * for pre-market, regular and after hours, but not for overnight, which gives only a price. */
uint8_t yahoo_trend_sessions(stock_market_t market);

/* Header lines for every request: the program's own name as User-Agent. A request with no name at all is answered 429;
 * the honest one is accepted (checked 2026-12-23 from the board: prices, year history and search). */
const char *const *yahoo_headers(void);

/* The URL of the day call or the year call. Returns the length, or 0 if the symbol is not valid or
 * the URL does not fit in `cap` bytes. The day call asks for the pre and post points only when `extended`
 * is on and the market has extended hours (Toronto never does), which makes the reply about a third smaller. */
size_t yahoo_url_day(char *buf, size_t cap, const char *symbol, bool extended);
size_t yahoo_url_year(char *buf, size_t cap, const char *symbol);

typedef enum {
    YAHOO_OK = 0,
    YAHOO_BAD_JSON,    /* not JSON, or cut off */
    YAHOO_API_ERROR,   /* {"chart":{"error":{...}}}, for example an unknown symbol */
    YAHOO_NO_DATA      /* valid JSON without a price */
} yahoo_status_t;

/* Fills `out` from a day reply. `now_unix` is the wall clock (0 when unknown, which gives the closed
 * state); `extended` is the user's pre-market and after-hours switch. Anything the reply lacks stays
 * invalid. `out->symbol` is kept; the rest is rewritten. On a failure `out` is untouched. */
yahoo_status_t yahoo_parse_day(const char *text, size_t len, int64_t now_unix, bool extended, stock_t *out);

/* Adds the returns, and the close block's change when it needs the history, from a year reply, and keeps its daily
 * closes in `history` (may be nullptr). Needs the day parsed first (`close_day`). On a failure both are untouched. */
yahoo_status_t yahoo_parse_year(const char *text, size_t len, stock_t *s, stock_history_t *history);

/* Calendar helpers, public for tests: days since 1970-01-01 of a civil date, and back. */
int32_t yahoo_days_from_civil(int y, int m, int d);
void    yahoo_civil_from_days(int32_t days, int *y, int *m, int *d);

#ifdef __cplusplus
}
#endif
#endif
