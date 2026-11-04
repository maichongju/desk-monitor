#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "stocks/stocks.h"
#include "stocks/yahoo.h"

static void price(int32_t cents, const char *want)
{
    char b[32];
    stocks_fmt_price(b, sizeof b, cents);
    if (strcmp(b, want) != 0) {
        fprintf(stderr, "price %d: got '%s', want '%s'\n", cents, b, want);
    }
    assert(strcmp(b, want) == 0);
    assert(strlen(b) <= 6 || cents < 0);   /* the 352 px slot holds six characters */
}

static void pct(int32_t h, const char *want)
{
    char b[32];
    stocks_fmt_pct(b, sizeof b, h);
    if (strcmp(b, want) != 0) {
        fprintf(stderr, "pct %d: got '%s', want '%s'\n", h, b, want);
    }
    assert(strcmp(b, want) == 0);
}

static void change(int32_t c, const char *want)
{
    char b[32];
    stocks_fmt_change(b, sizeof b, c);
    if (strcmp(b, want) != 0) {
        fprintf(stderr, "change %d: got '%s', want '%s'\n", c, b, want);
    }
    assert(strcmp(b, want) == 0);
}

int main(void)
{
    /* Prices: two decimals below 1000, one below 10000, none above. */
    price(18723, "187.23");
    price(5, "0.05");
    price(99999, "999.99");
    price(100000, "1000.0");
    price(142350, "1423.5");
    price(999949, "9999.5");
    price(999950, "10000");   /* would round to "10000.0" otherwise: seven characters */
    price(71245000, "712450");

    change(123, "+1.23");
    change(-123, "-1.23");
    change(0, "+0.00");
    change(-125000, "-1250.0");
    change(1500000, "+15000");

    /* Percents: two decimals below 100, one below 1000, none above; the sign is always there. */
    pct(123, "+1.23%");
    pct(-123, "-1.23%");
    pct(0, "+0.00%");
    pct(9994, "+99.94%");
    pct(9995, "+100.0%");   /* rounds up into the next band */
    pct(10820, "+108.2%");
    pct(-10820, "-108.2%");
    pct(14630, "+146.3%");
    pct(123400, "+1234%");
    pct(99949, "+999.5%");
    pct(99950, "+1000%");

    char b[32];
    stocks_fmt_pct_abs(b, sizeof b, -80);
    assert(strcmp(b, "0.80%") == 0);
    stocks_fmt_pct_abs(b, sizeof b, 123400);
    assert(strcmp(b, "1234%") == 0);
    stocks_fmt_return(b, sizeof b, 120);
    assert(strcmp(b, "1.2%") == 0);
    stocks_fmt_return(b, sizeof b, -640);
    assert(strcmp(b, "6.4%") == 0);
    stocks_fmt_return(b, sizeof b, 14630);
    assert(strcmp(b, "146.3%") == 0);
    stocks_fmt_return(b, sizeof b, 99949);
    assert(strcmp(b, "999.5%") == 0);
    stocks_fmt_return(b, sizeof b, 99950);
    assert(strcmp(b, "1000%") == 0);

    /* Percent of a base. */
    opt_i32_t p = stocks_pct_of(34510, 34463);
    assert(p.valid && p.v == 14);   /* the AAPL example in design.md: +0.14% */
    p = stocks_pct_of(33832, 34463);
    assert(p.valid && p.v == -183);
    assert(!stocks_pct_of(100, 0).valid && !stocks_pct_of(100, -5).valid);
    p = stocks_pct_of(1, 3);   /* -66.67% */
    assert(p.valid && p.v == -6667);

    /* Markets and symbols. */
    assert(stocks_market("RY.TO") == MARKET_TORONTO && stocks_market("RY") == MARKET_US);
    assert(stocks_market("BRK.A") == MARKET_US && stocks_market(".TO") == MARKET_US);
    assert(strcmp(stocks_default_currency("RY.TO"), "CAD") == 0 && strcmp(stocks_default_currency("AAPL"), "USD") == 0);
    char sym[32] = "brk-b";
    assert(stocks_symbol_normalize(sym) && strcmp(sym, "BRK-B") == 0);
    strcpy(sym, "^gspc");
    assert(stocks_symbol_normalize(sym) && strcmp(sym, "^GSPC") == 0);
    strcpy(sym, "");
    assert(!stocks_symbol_normalize(sym));
    strcpy(sym, "a b");
    assert(!stocks_symbol_normalize(sym));
    strcpy(sym, "TOOLONGSYMBOLX");
    assert(!stocks_symbol_normalize(sym));

    /* Sessions and the axis, from the Yahoo table. */
    size_t n;
    const session_row_t *us = yahoo_sessions(MARKET_US, &n);
    int tue = 2, sat = 6, sun = 0;
    assert(stocks_session_at(us, n, tue, 3 * 60 + 59) == STOCK_OVERNIGHT);
    assert(stocks_session_at(us, n, tue, 4 * 60) == STOCK_PRE);
    assert(stocks_session_at(us, n, tue, 9 * 60 + 29) == STOCK_PRE);
    assert(stocks_session_at(us, n, tue, 9 * 60 + 30) == STOCK_REGULAR);
    assert(stocks_session_at(us, n, tue, 16 * 60) == STOCK_AFTER);
    assert(stocks_session_at(us, n, tue, 20 * 60) == STOCK_OVERNIGHT);
    assert(stocks_session_at(us, n, sat, 12 * 60) == STOCK_CLOSED);
    assert(stocks_session_at(us, n, sat, 22 * 60) == STOCK_CLOSED);   /* Friday and Saturday nights have no overnight */
    assert(stocks_session_at(us, n, sun, 21 * 60) == STOCK_OVERNIGHT);
    assert(stocks_session_at(us, n, sun, 2 * 60) == STOCK_CLOSED);

    uint8_t us_trend = yahoo_trend_sessions(MARKET_US), to_trend = yahoo_trend_sessions(MARKET_TORONTO);
    stock_axis_t ax = stocks_axis(us, n, us_trend, true);
    assert(ax.from_min == 4 * 60 && ax.to_min == 20 * 60);   /* overnight has a price but no history: not on the trend */
    ax = stocks_axis(us, n, us_trend, false);
    assert(ax.from_min == 9 * 60 + 30 && ax.to_min == 16 * 60);
    const session_row_t *to = yahoo_sessions(MARKET_TORONTO, &n);
    ax = stocks_axis(to, n, to_trend, true);
    assert(ax.from_min == 9 * 60 + 30 && ax.to_min == 16 * 60);   /* Toronto has no extended hours */
    ax = stocks_axis(nullptr, 0, us_trend, true);
    assert(ax.from_min == 9 * 60 + 30 && ax.to_min == 16 * 60);

    /* A provider that later has overnight history adds the session to its list and the axis follows. */
    n = 0;
    us = yahoo_sessions(MARKET_US, &n);
    ax = stocks_axis(us, n, us_trend | STOCK_SESSION_BIT(STOCK_OVERNIGHT), true);
    assert(ax.from_min == 0 && ax.to_min == 24 * 60);

    assert(strcmp(stocks_session_word(STOCK_REGULAR), "Open") == 0);
    assert(strcmp(stocks_session_word(STOCK_AFTER), "After hours") == 0);
    assert(strcmp(stocks_session_word(STOCK_CLOSED), "Closed") == 0);

    /* The record is small enough to live in the store. */
    assert(sizeof(stocks_rec_t) < 16 * 1024);

    printf("test_stocks: ok\n");
    return 0;
}
