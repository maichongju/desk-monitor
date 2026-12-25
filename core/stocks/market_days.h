/* When the stock markets trade: weekends, holidays, short days and the hours of each session, worked out from the rules of
 * the two exchanges (New York and Toronto), so nothing is fetched and no table of dates grows old. test_market_days.c compares
 * them with the dates the exchanges have published. Times are the exchange's own. A closure nobody could plan is not known
 * here; yahoo.c and stocks_fetch.c look for one. Pure C, no LVGL, no platform headers. */
#ifndef MARKET_DAYS_H
#define MARKET_DAYS_H

#include <stdint.h>

#include "stocks/stocks.h"

#ifdef __cplusplus
extern "C" {
#endif

constexpr int MARKET_OPENS = 9 * 60 + 30;
constexpr int MARKET_CLOSES = 16 * 60;
constexpr int MARKET_CLOSES_EARLY = 13 * 60;

/* The hours on `day` (days since 1970-01-01). A day without trading gives all zeros. */
market_hours_t market_hours(stock_market_t market, int32_t day);

/* The same with another closing time; after hours follow it for four hours. */
market_hours_t market_hours_until(stock_market_t market, int close);

/* Which session `minute` of `day` belongs to, `hours` being those of that day. Overnight trading (US only) starts at 20:00 on
 * the evening before a trading day and ends at 4:00, so it is there on Sunday and on Thanksgiving, but not on Friday or on
 * the evening before a holiday. */
stock_session_t market_session(stock_market_t market, const market_hours_t *hours, int32_t day, int minute);

#ifdef __cplusplus
}
#endif
#endif
