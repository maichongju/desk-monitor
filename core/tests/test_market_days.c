#include <assert.h>
#include <stdio.h>

#include "stocks/market_days.h"
#include "stocks/yahoo.h"

typedef struct {
    int y, m, d;
} date_t;

/* As the exchanges publish them, read 2026-12-24: nyse.com, "Holidays & Trading Hours", and tsx.com, "Calendar". Dates that fall
 * on a weekend anyway are not listed there either. */
static const date_t US_CLOSED[] = {
    {2026, 1, 1}, {2026, 1, 19}, {2026, 2, 16}, {2026, 4, 3}, {2026, 5, 25}, {2026, 6, 19}, {2026, 7, 3}, {2026, 9, 7}, {2026, 11, 26}, {2026, 12, 25},
    {2027, 1, 1}, {2027, 1, 18}, {2027, 2, 15}, {2027, 3, 26}, {2027, 5, 31}, {2027, 6, 18}, {2027, 7, 5}, {2027, 9, 6}, {2027, 11, 25}, {2027, 12, 24},
    {2028, 1, 17}, {2028, 2, 21}, {2028, 4, 14}, {2028, 5, 29}, {2028, 6, 19}, {2028, 7, 4}, {2028, 9, 4}, {2028, 11, 23}, {2028, 12, 25},
};
static const date_t US_SHORT[] = {{2026, 11, 27}, {2026, 12, 24}, {2027, 11, 26}, {2028, 7, 3}, {2028, 11, 24}};
static const date_t TORONTO_CLOSED[] = {
    {2026, 1, 1}, {2026, 2, 16}, {2026, 4, 3}, {2026, 5, 18}, {2026, 7, 1}, {2026, 8, 3}, {2026, 9, 7}, {2026, 10, 12}, {2026, 12, 25}, {2026, 12, 28},
    {2027, 1, 1}, {2027, 2, 15}, {2027, 3, 26}, {2027, 5, 24}, {2027, 7, 1}, {2027, 8, 2}, {2027, 9, 6}, {2027, 10, 11}, {2027, 12, 27}, {2027, 12, 28},
};
static const date_t TORONTO_SHORT[] = {{2026, 12, 24}, {2027, 12, 24}};
/* blueocean-tech.io, "Trading Updates": the evenings of 2026 and 2027 without overnight trading. */
static const date_t NO_NIGHT[] = {
    {2026, 12, 31}, {2026, 1, 18}, {2026, 2, 15}, {2026, 4, 2}, {2026, 5, 24}, {2026, 6, 18}, {2026, 7, 2}, {2026, 9, 6}, {2026, 11, 25}, {2026, 12, 24},
    {2027, 1, 17}, {2027, 2, 14}, {2027, 3, 25}, {2027, 5, 30}, {2027, 6, 17}, {2027, 7, 4}, {2027, 9, 5}, {2027, 11, 24}, {2027, 12, 23},
};
#define COUNT(a) (sizeof(a) / sizeof(a)[0])

static bool listed(const date_t *list, size_t n, int32_t day)
{
    for (size_t i = 0; i < n; i++) {
        if (yahoo_days_from_civil(list[i].y, list[i].m, list[i].d) == day) {
            return true;
        }
    }
    return false;
}

static int weekday(int32_t day)
{
    return (day + 4) % 7;
}

/* Every single day of the published years: closed and short exactly where the exchange says so. */
static void every_day(stock_market_t market, int from, int to, const date_t *closed, size_t nc, const date_t *early, size_t ne)
{
    size_t c = 0, e = 0;
    for (int32_t day = yahoo_days_from_civil(from, 1, 1); day < yahoo_days_from_civil(to + 1, 1, 1); day++) {
        market_hours_t h = market_hours(market, day);
        bool weekend = weekday(day) == 0 || weekday(day) == 6, off = listed(closed, nc, day), half = listed(early, ne, day);
        assert((h.close == 0) == (weekend || off));
        assert(h.early == half && (h.close == 0 || h.close == (half ? 13 * 60 : 16 * 60)));
        c += off;
        e += half;
    }
    assert(c == nc && e == ne);
}

static stock_session_t at(stock_market_t market, date_t d, int hour, int minute)
{
    int32_t day = yahoo_days_from_civil(d.y, d.m, d.d);
    market_hours_t h = market_hours(market, day);
    return market_session(market, &h, day, hour * 60 + minute);
}

static void sessions(void)
{
    const date_t normal = {2026, 12, 22}, eve = {2026, 12, 24}, christmas = {2026, 12, 25}, saturday = {2026, 12, 26}, sunday = {2026, 12, 27};
    assert(at(MARKET_US, normal, 3, 59) == STOCK_OVERNIGHT && at(MARKET_US, normal, 4, 0) == STOCK_PRE);
    assert(at(MARKET_US, normal, 9, 29) == STOCK_PRE && at(MARKET_US, normal, 9, 30) == STOCK_REGULAR);
    assert(at(MARKET_US, normal, 15, 59) == STOCK_REGULAR && at(MARKET_US, normal, 16, 0) == STOCK_AFTER);
    assert(at(MARKET_US, normal, 19, 59) == STOCK_AFTER && at(MARKET_US, normal, 20, 0) == STOCK_OVERNIGHT);

    /* The day before Christmas: the close at 13:00, after hours until 17:00, and nothing in the evening. */
    assert(at(MARKET_US, eve, 2, 0) == STOCK_OVERNIGHT && at(MARKET_US, eve, 4, 0) == STOCK_PRE);
    assert(at(MARKET_US, eve, 12, 59) == STOCK_REGULAR && at(MARKET_US, eve, 13, 0) == STOCK_AFTER);
    assert(at(MARKET_US, eve, 16, 59) == STOCK_AFTER && at(MARKET_US, eve, 17, 0) == STOCK_CLOSED);
    assert(at(MARKET_US, eve, 21, 0) == STOCK_CLOSED);
    for (int hour = 0; hour < 24; hour++) {
        assert(at(MARKET_US, christmas, hour, 0) == STOCK_CLOSED && at(MARKET_US, saturday, hour, 0) == STOCK_CLOSED);
        assert(at(MARKET_US, sunday, hour, 0) == (hour >= 20 ? STOCK_OVERNIGHT : STOCK_CLOSED));
    }
    /* A holiday before a trading day has overnight trading in the evening. */
    assert(at(MARKET_US, (date_t){2026, 11, 26}, 12, 0) == STOCK_CLOSED && at(MARKET_US, (date_t){2026, 11, 26}, 20, 0) == STOCK_OVERNIGHT);

    /* Toronto has regular hours only. */
    assert(at(MARKET_TORONTO, normal, 9, 29) == STOCK_CLOSED && at(MARKET_TORONTO, normal, 9, 30) == STOCK_REGULAR);
    assert(at(MARKET_TORONTO, normal, 16, 0) == STOCK_CLOSED && at(MARKET_TORONTO, normal, 21, 0) == STOCK_CLOSED);
    assert(at(MARKET_TORONTO, eve, 12, 59) == STOCK_REGULAR && at(MARKET_TORONTO, eve, 13, 0) == STOCK_CLOSED);
    /* Boxing Day kept on Monday: Toronto is closed, New York is not. */
    assert(at(MARKET_TORONTO, (date_t){2026, 12, 28}, 12, 0) == STOCK_CLOSED && at(MARKET_US, (date_t){2026, 12, 28}, 12, 0) == STOCK_REGULAR);
}

int main(void)
{
    every_day(MARKET_US, 2026, 2028, US_CLOSED, COUNT(US_CLOSED), US_SHORT, COUNT(US_SHORT));
    every_day(MARKET_TORONTO, 2026, 2027, TORONTO_CLOSED, COUNT(TORONTO_CLOSED), TORONTO_SHORT, COUNT(TORONTO_SHORT));
    for (int32_t day = yahoo_days_from_civil(2026, 1, 1); day < yahoo_days_from_civil(2027, 12, 31); day++) {
        market_hours_t h = market_hours(MARKET_US, day);
        bool night = market_session(MARKET_US, &h, day, 22 * 60) == STOCK_OVERNIGHT;
        assert(night == (weekday(day) <= 4 && !listed(NO_NIGHT, COUNT(NO_NIGHT), day)));
    }
    sessions();
    printf("test_market_days: ok\n");
    return 0;
}
