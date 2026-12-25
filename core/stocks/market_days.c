#include "stocks/market_days.h"

#include "stocks/yahoo.h"   /* the calendar helpers */

constexpr int PRE_STARTS = 4 * 60;
constexpr int AFTER_LASTS = 4 * 60;
constexpr int NIGHT_STARTS = 20 * 60;

enum { SUN, MON, TUE, WED, THU, FRI, SAT };

static int weekday(int32_t day)
{
    return (int)(((day + THU) % 7 + 7) % 7);   /* 1970-01-01 was a Thursday */
}

/* The `n`th `wd` of a month. */
static int32_t nth(int y, int m, int wd, int n)
{
    int32_t first = yahoo_days_from_civil(y, m, 1);
    return first + (wd - weekday(first) + 7) % 7 + 7 * (n - 1);
}

/* The last Monday on or before a date. */
static int32_t monday_by(int y, int m, int d)
{
    int32_t day = yahoo_days_from_civil(y, m, d);
    return day - (weekday(day) + 6) % 7;
}

/* Two days before Easter Sunday (the Gregorian rule by Meeus, Jones and Butcher). */
static int32_t good_friday(int y)
{
    int a = y % 19, b = y / 100, c = y % 100;
    int h = (19 * a + b - b / 4 - (b - (b + 8) / 25 + 1) / 3 + 15) % 30;
    int l = (32 + 2 * (b % 4) + 2 * (c / 4) - h - c % 4) % 7;
    int n = h + l - 7 * ((a + 11 * h + 22 * l) / 451) + 114;
    return yahoo_days_from_civil(y, n / 31, n % 31 + 1) - 2;
}

/* New York: a holiday on a Sunday is kept on Monday, one on a Saturday on Friday. */
static int32_t kept_us(int y, int m, int d)
{
    int32_t day = yahoo_days_from_civil(y, m, d);
    return weekday(day) == SUN ? day + 1 : weekday(day) == SAT ? day - 1 : day;
}

static bool holiday_us(int32_t day, int y)
{
    int32_t new_year = yahoo_days_from_civil(y, 1, 1);   /* on a Saturday it is not kept: Friday ends the year */
    return day == (weekday(new_year) == SUN ? new_year + 1 : new_year) || day == nth(y, 1, MON, 3) || day == nth(y, 2, MON, 3) ||
           day == good_friday(y) || day == monday_by(y, 5, 31) || day == kept_us(y, 6, 19) || day == kept_us(y, 7, 4) ||
           day == nth(y, 9, MON, 1) || day == nth(y, 11, THU, 4) || day == kept_us(y, 12, 25);
}

/* Not asked about a holiday: a 24 December or 3 July that is one (Christmas or 4 July on a Saturday) never comes here. */
static bool short_us(int32_t day, int y)
{
    return day == nth(y, 11, THU, 4) + 1 || day == yahoo_days_from_civil(y, 12, 24) || day == yahoo_days_from_civil(y, 7, 3);
}

/* Toronto: a holiday at the weekend is kept on Monday. */
static int32_t kept_toronto(int y, int m, int d)
{
    int32_t day = yahoo_days_from_civil(y, m, d);
    return weekday(day) == SUN ? day + 1 : weekday(day) == SAT ? day + 2 : day;
}

static bool holiday_toronto(int32_t day, int y)
{
    int32_t christmas = kept_toronto(y, 12, 25);
    int32_t boxing = weekday(christmas) == FRI ? christmas + 3 : christmas + 1;   /* the trading day after it */
    return day == kept_toronto(y, 1, 1) || day == nth(y, 2, MON, 3) || day == good_friday(y) || day == monday_by(y, 5, 24) ||
           day == kept_toronto(y, 7, 1) || day == nth(y, 8, MON, 1) || day == nth(y, 9, MON, 1) || day == nth(y, 10, MON, 2) ||
           day == christmas || day == boxing;
}

market_hours_t market_hours_until(stock_market_t market, int close)
{
    bool us = market == MARKET_US;
    return (market_hours_t){.pre = (uint16_t)(us ? PRE_STARTS : MARKET_OPENS), .open = (uint16_t)MARKET_OPENS, .close = (uint16_t)close,
                            .after = (uint16_t)(us ? close + AFTER_LASTS : close), .early = close < MARKET_CLOSES};
}

market_hours_t market_hours(stock_market_t market, int32_t day)
{
    int y, m, d, wd = weekday(day);
    yahoo_civil_from_days(day, &y, &m, &d);
    if (wd == SUN || wd == SAT || (market == MARKET_US ? holiday_us(day, y) : holiday_toronto(day, y))) {
        return (market_hours_t){};
    }
    bool early = market == MARKET_US ? short_us(day, y) : (m == 12 && d == 24);
    return market_hours_until(market, early ? MARKET_CLOSES_EARLY : MARKET_CLOSES);
}

stock_session_t market_session(stock_market_t market, const market_hours_t *h, int32_t day, int minute)
{
    if (minute >= h->open && minute < h->close) {
        return STOCK_REGULAR;
    }
    if (minute >= h->pre && minute < h->open) {
        return STOCK_PRE;
    }
    if (minute >= h->close && minute < h->after) {
        return STOCK_AFTER;
    }
    if (market == MARKET_US && ((minute < PRE_STARTS && h->close != 0) ||
                                (minute >= NIGHT_STARTS && market_hours(market, day + 1).close != 0))) {
        return STOCK_OVERNIGHT;
    }
    return STOCK_CLOSED;
}
