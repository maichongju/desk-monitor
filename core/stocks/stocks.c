#include "stocks/stocks.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "stocks/yahoo.h"   /* the calendar helpers */

stock_market_t stocks_market(const char *symbol)
{
    size_t n = strlen(symbol);
    return n > 3 && strcmp(symbol + n - 3, ".TO") == 0 ? MARKET_TORONTO : MARKET_US;
}

const char *stocks_default_currency(const char *symbol)
{
    return stocks_market(symbol) == MARKET_TORONTO ? "CAD" : "USD";
}

bool stocks_symbol_normalize(char *s)
{
    size_t n = strlen(s);
    if (n == 0 || n >= (size_t)STOCK_SYMBOL_MAX) {
        return false;
    }
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)toupper((unsigned char)s[i]);
        if (!isalnum(c) && c != '.' && c != '-' && c != '^') {
            return false;
        }
        s[i] = (char)c;
    }
    return true;
}

/* ---- formatting ---- */

/* Writes the unsigned number `cents` / 100 rounded to `places` decimals (2, 1 or 0). */
static void put_number(char *buf, size_t cap, int64_t cents, int places)
{
    if (places == 1) {
        int64_t tenths = (cents + 5) / 10;
        snprintf(buf, cap, "%lld.%lld", (long long)(tenths / 10), (long long)(tenths % 10));
    } else if (places == 0) {
        snprintf(buf, cap, "%lld", (long long)((cents + 50) / 100));
    } else {
        snprintf(buf, cap, "%lld.%02lld", (long long)(cents / 100), (long long)(cents % 100));
    }
}

static int price_places(int64_t cents)
{
    return cents < 100'000 ? 2 : cents < 999'950 ? 1 : 0;   /* on the rounded value, so 9999.96 is "10000" */
}

size_t stocks_fmt_price(char *buf, size_t cap, int32_t cents)
{
    int64_t a = cents < 0 ? -(int64_t)cents : cents;
    char num[24];
    put_number(num, sizeof num, a, price_places(a));
    return (size_t)snprintf(buf, cap, "%s%s", cents < 0 ? "-" : "", num);
}

size_t stocks_fmt_change(char *buf, size_t cap, int32_t cents)
{
    int64_t a = cents < 0 ? -(int64_t)cents : cents;
    char num[24];
    put_number(num, sizeof num, a, price_places(a));
    return (size_t)snprintf(buf, cap, "%c%s", cents < 0 ? '-' : '+', num);
}

size_t stocks_fmt_pct(char *buf, size_t cap, int32_t hundredths)
{
    int64_t a = hundredths < 0 ? -(int64_t)hundredths : hundredths;
    char num[24];
    /* The limits are on the rounded value, so 99.996 does not print as "100.00". */
    int places = a < 9'995 ? 2 : a < 99'950 ? 1 : 0;
    put_number(num, sizeof num, a, places);
    return (size_t)snprintf(buf, cap, "%c%s%%", hundredths < 0 ? '-' : '+', num);
}

size_t stocks_fmt_pct_abs(char *buf, size_t cap, int32_t hundredths)
{
    char num[32];
    size_t n = stocks_fmt_pct(num, sizeof num, hundredths);
    return (size_t)snprintf(buf, cap, "%s", n > 0 ? num + 1 : num);
}

size_t stocks_fmt_return(char *buf, size_t cap, int32_t hundredths)
{
    int64_t a = hundredths < 0 ? -(int64_t)hundredths : hundredths;
    char num[24];
    put_number(num, sizeof num, a, a < 99'950 ? 1 : 0);
    return (size_t)snprintf(buf, cap, "%s%%", num);
}

opt_i32_t stocks_pct_of(int32_t value, int32_t base)
{
    if (base <= 0) {
        return (opt_i32_t){};
    }
    int64_t num = ((int64_t)value - base) * 10'000;
    int64_t half = base / 2;
    int64_t r = (num >= 0 ? num + half : num - half) / base;
    return (opt_i32_t){.valid = true, .v = (int32_t)r};
}

/* ---- history ---- */

bool stocks_history_window(const stock_history_t *h, stock_period_t period, size_t *first, size_t *count, bool *full)
{
    size_t n = h->count < STOCK_HISTORY_MAX ? h->count : STOCK_HISTORY_MAX;
    if (n == 0) {
        return false;
    }
    int32_t last = h->day[n - 1];
    size_t from = 0;
    bool whole = false;
    if (period == STOCK_PERIOD_5D) {
        whole = n >= 6;
        from = whole ? n - 6 : 0;
    } else if (period == STOCK_PERIOD_52W) {
        int32_t start = last - 364;
        whole = h->day[0] <= start + 7;   /* a week's slack: the year reply starts on a trading day */
        while (from + 1 < n && h->day[from] < start) {
            from++;
        }
    } else {
        int y, m, d;
        yahoo_civil_from_days(last, &y, &m, &d);
        m -= period == STOCK_PERIOD_3M ? 3 : 6;
        if (m < 1) {
            m += 12;
            y--;
        }
        int32_t start = yahoo_days_from_civil(y, m, d < 28 ? d : 28);
        for (size_t i = 0; i < n && h->day[i] <= start; i++) {
            from = i;
            whole = true;
        }
    }
    *first = from;
    *count = n - from;
    *full = whole;
    return true;
}

/* ---- sessions ---- */

const char *stocks_session_word(stock_session_t s)
{
    switch (s) {
    case STOCK_PRE:       return "Pre-market";
    case STOCK_REGULAR:   return "Open";
    case STOCK_AFTER:     return "After hours";
    case STOCK_OVERNIGHT: return "Overnight";
    default:              return "Closed";
    }
}

stock_session_t stocks_session_at(const session_row_t *rows, size_t n, int weekday, int minute)
{
    for (size_t i = 0; i < n; i++) {
        if ((rows[i].days >> weekday & 1) && minute >= rows[i].from_min && minute < rows[i].to_min) {
            return rows[i].session;
        }
    }
    return STOCK_CLOSED;
}

stock_axis_t stocks_axis(const session_row_t *rows, size_t n, uint8_t trend, bool extended)
{
    uint16_t lo = 24 * 60, hi = 0;
    for (size_t i = 0; i < n; i++) {
        bool regular = rows[i].session == STOCK_REGULAR;
        if (!(trend & STOCK_SESSION_BIT(rows[i].session)) || (!regular && !extended)) {
            continue;
        }
        lo = rows[i].from_min < lo ? rows[i].from_min : lo;
        hi = rows[i].to_min > hi ? rows[i].to_min : hi;
    }
    if (hi <= lo) {
        return (stock_axis_t){.from_min = 9 * 60 + 30, .to_min = 16 * 60};
    }
    return (stock_axis_t){.from_min = lo, .to_min = hi};
}
