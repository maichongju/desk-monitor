#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "stocks/yahoo.h"

/* A day reply shaped like Yahoo's for AAPL on Monday 2026-11-02 (all times New York, UTC-5): the
 * regular close 338.32 against Friday's 344.63, an overnight price of 329.06, and a few 5-minute points
 * in each session. `%s` takes extra meta. */
#define TOP "{\"chart\":{\"result\":[{\"meta\":{\"currency\":\"USD\",\"symbol\":\"%s\",\"hasPrePostMarketData\":%s,"
#define META                                                                                           \
    "\"gmtoffset\":-18000,\"regularMarketTime\":%lld,\"regularMarketPrice\":338.32,"                    \
    "\"fulldayPrice\":329.06,\"fiftyTwoWeekHigh\":351.73,\"fiftyTwoWeekLow\":243.42,"                   \
    "\"regularMarketDayHigh\":343.78,\"regularMarketDayLow\":335.84,\"longName\":\"Apple Inc.\","       \
    "\"previousClose\":344.63,\"chartPreviousClose\":344.63,"                                           \
    "\"currentTradingPeriod\":{\"pre\":{\"start\":1793610000,\"end\":1793629800,\"gmtoffset\":-18000}," \
    "\"regular\":{\"start\":1793629800,\"end\":1793653200,\"gmtoffset\":-18000},"                       \
    "\"post\":{\"start\":1793653200,\"end\":1793667600,\"gmtoffset\":-18000}}},"
/* 04:05 pre, 09:30 and 15:55 regular, 16:05 and 16:10 after (one null). */
#define SERIES                                                                                     \
    "\"timestamp\":[1793610300,1793629800,1793652900,1793653500,1793653800],"                      \
    "\"indicators\":{\"quote\":[{\"close\":[340.0,341.5,338.3,339.1,null]}]}}],\"error\":null}}"

static char reply[8192];

static size_t make(const char *symbol, bool prepost, long long last_trade)
{
    int n = snprintf(reply, sizeof reply, TOP META SERIES, symbol, prepost ? "true" : "false", last_trade);
    assert(n > 0 && (size_t)n < sizeof reply);
    return (size_t)n;
}

static yahoo_status_t parse(const char *symbol, bool prepost, long long last_trade, int64_t now, bool ext, stock_t *out)
{
    size_t n = make(symbol, prepost, last_trade);
    *out = (stock_t){};
    snprintf(out->symbol, sizeof out->symbol, "%s", symbol);
    return yahoo_parse_day(reply, n, now, ext, out);
}

constexpr int64_t T_REGULAR = 1793640000;   /* Monday 12:20 */
constexpr int64_t T_POST = 1793655000;      /* Monday 16:30 */
constexpr int64_t T_NIGHT = 1793674440;     /* Monday 21:54 */
constexpr int64_t T_PRE = 1793614000;       /* Monday 05:06 */
constexpr int64_t T_SAT = 1794072000;       /* Saturday 12:20 */
constexpr int64_t T_FRI_NIGHT = 1794021600; /* Friday 22:20 */
constexpr int64_t T_SUN_NIGHT = 1794190800; /* Sunday 21:20 */
constexpr long long CLOSE_TIME = 1793653201;

static void check_urls(void)
{
    char u[YAHOO_URL_MAX];
    assert(yahoo_url_day(u, sizeof u, "aapl", true) > 0);
    assert(strcmp(u, "https://query1.finance.yahoo.com/v8/finance/chart/AAPL?interval=5m&range=1d&includePrePost=true") == 0);
    /* The pre and post points are asked for only where they are shown. */
    assert(yahoo_url_day(u, sizeof u, "aapl", false) > 0);
    assert(strcmp(u, "https://query1.finance.yahoo.com/v8/finance/chart/AAPL?interval=5m&range=1d") == 0);
    assert(yahoo_url_day(u, sizeof u, "ry.to", true) > 0 && strstr(u, "includePrePost") == nullptr);
    assert(yahoo_url_year(u, sizeof u, "RY.TO") > 0);
    assert(strstr(u, "/chart/RY.TO?interval=1d&range=1y"));
    assert(yahoo_url_day(u, sizeof u, "^gspc", true) > 0 && strstr(u, "/chart/%5EGSPC?"));
    assert(yahoo_url_day(u, sizeof u, "bad sym", true) == 0 && yahoo_url_day(u, sizeof u, "", true) == 0);
    assert(yahoo_url_day(u, 20, "AAPL", true) == 0);
    assert(yahoo_headers()[0] != nullptr && strcmp(yahoo_headers()[0], "User-Agent: SmartDashboard/0.1") == 0);
    assert(yahoo_headers()[1] == nullptr);
}

static void check_calendar(void)
{
    assert(yahoo_days_from_civil(1970, 1, 1) == 0);
    assert(yahoo_days_from_civil(2026, 11, 2) == 1793577600 / 86400);
    for (int32_t d = -800; d < 30000; d += 37) {
        int y, m, dd;
        yahoo_civil_from_days(d, &y, &m, &dd);
        assert(yahoo_days_from_civil(y, m, dd) == d);
    }
}

static void check_sessions(void)
{
    stock_t s;

    /* Regular hours: the live price is the regular price, measured from the previous close. */
    assert(parse("AAPL", true, T_REGULAR, T_REGULAR, true, &s) == YAHOO_OK);
    assert(s.have && s.session == STOCK_REGULAR && strcmp(s.name, "Apple Inc.") == 0 && strcmp(s.currency, "USD") == 0);
    assert(s.price.v == 33832 && s.base.v == 34463 && s.chg.v == -631 && s.pct.v == -183);
    assert(s.ref_price.v == 34463 && !s.ref_is_close && !s.ref_pct.valid);   /* yesterday's change waits for the year call */
    assert(s.day_low.v == 33584 && s.day_high.v == 34378 && s.wk_low.v == 24342 && s.wk_high.v == 35173);
    assert(s.close_day == yahoo_days_from_civil(2026, 11, 2));
    assert(s.series[49] == 34000 && s.series[114] == 34150 && s.series[191] == 33830);
    assert(s.series[193] == 33910 && s.series[194] == 0 && s.series[0] == 0);   /* a null point is a gap */
    assert(!s.ret_5d.valid && !s.ret_3m.valid && !s.ret_ytd.valid);

    /* After hours: the last post-market point, measured from the close; the close block shows "close". */
    assert(parse("AAPL", true, CLOSE_TIME, T_POST, true, &s) == YAHOO_OK);
    assert(s.session == STOCK_AFTER && s.price.v == 33910 && s.base.v == 33832 && s.chg.v == 78 && s.pct.v == 23);
    assert(s.ref_is_close && s.ref_price.v == 33832 && s.ref_pct.valid && s.ref_pct.v == -183);

    /* Overnight: Yahoo's fulldayPrice, measured from the close. */
    assert(parse("AAPL", true, CLOSE_TIME, T_NIGHT, true, &s) == YAHOO_OK);
    assert(s.session == STOCK_OVERNIGHT && s.price.v == 32906 && s.base.v == 33832 && s.chg.v == -926 && s.pct.v == -274);
    assert(s.ref_is_close && s.ref_price.v == 33832 && s.ref_pct.v == -183);

    /* Pre-market: the last pre point, measured from the previous close. */
    assert(parse("AAPL", true, CLOSE_TIME, T_PRE, true, &s) == YAHOO_OK);
    assert(s.session == STOCK_PRE && s.price.v == 34000 && s.base.v == 34463 && s.chg.v == -463 && s.pct.v == -134);
    assert(!s.ref_is_close && s.ref_price.v == 34463 && !s.ref_pct.valid);
    /* The reply still carries yesterday's close as the regular price: that is the "prev close". */
    assert(parse("AAPL", true, 1793560000, T_PRE, true, &s) == YAHOO_OK);
    assert(s.session == STOCK_PRE && s.base.v == 33832 && s.chg.v == 168 && s.pct.v == 50);
    assert(!s.ref_is_close && s.ref_price.v == 33832 && s.ref_pct.v == -183);

    /* Extended hours switched off: closed, last close against the previous close. */
    assert(parse("AAPL", true, CLOSE_TIME, T_NIGHT, false, &s) == YAHOO_OK);
    assert(s.session == STOCK_CLOSED && s.price.v == 33832 && s.base.v == 34463 && s.pct.v == -183);
    assert(parse("AAPL", true, CLOSE_TIME, T_POST, false, &s) == YAHOO_OK && s.session == STOCK_CLOSED);

    /* Weekend: no overnight on Friday and Saturday nights, but Sunday evening has it. */
    assert(parse("AAPL", true, CLOSE_TIME, T_SAT, true, &s) == YAHOO_OK && s.session == STOCK_CLOSED);
    assert(parse("AAPL", true, CLOSE_TIME, T_FRI_NIGHT, true, &s) == YAHOO_OK && s.session == STOCK_CLOSED);
    assert(parse("AAPL", true, CLOSE_TIME, T_SUN_NIGHT, true, &s) == YAHOO_OK && s.session == STOCK_OVERNIGHT);

    /* Unknown wall clock: closed. */
    assert(parse("AAPL", true, CLOSE_TIME, 0, true, &s) == YAHOO_OK && s.session == STOCK_CLOSED && s.price.v == 33832);

    /* Toronto never has extended hours, whatever the reply says. */
    assert(parse("RY.TO", true, CLOSE_TIME, T_NIGHT, true, &s) == YAHOO_OK && s.session == STOCK_CLOSED);
    assert(parse("RY.TO", true, CLOSE_TIME, T_POST, true, &s) == YAHOO_OK && s.session == STOCK_CLOSED);
    assert(parse("RY.TO", false, T_REGULAR, T_REGULAR, true, &s) == YAHOO_OK && s.session == STOCK_REGULAR);

    /* A bare reply: the currency follows the symbol, and one missing field costs only itself. */
    static const char BARE[] = "{\"chart\":{\"result\":[{\"meta\":{\"regularMarketPrice\":10.5,\"previousClose\":10.0}}],\"error\":null}}";
    s = (stock_t){.symbol = "RY.TO"};
    assert(yahoo_parse_day(BARE, sizeof BARE - 1, 0, true, &s) == YAHOO_OK);
    assert(strcmp(s.currency, "CAD") == 0 && s.name[0] == '\0' && s.pct.v == 500 && s.chg.v == 50);
    assert(!s.day_low.valid && !s.wk_high.valid && s.close_day == 0);
    for (int i = 0; i < STOCK_SLOTS; i++) {
        assert(s.series[i] == 0);
    }
}

/* A day reply with the regular hours and exchange given; one price at 10:00 of that day and one at `last`. */
static stock_session_t special(const char *symbol, const char *zone, int64_t open, int64_t close, int64_t last, int64_t now, stock_t *s)
{
    int n = snprintf(reply, sizeof reply,
                     "{\"chart\":{\"result\":[{\"meta\":{\"hasPrePostMarketData\":true,\"gmtoffset\":-18000,\"exchangeTimezoneName\":\"%s\","
                     "\"regularMarketTime\":%lld,\"regularMarketPrice\":100,\"fulldayPrice\":100,\"previousClose\":99,"
                     "\"currentTradingPeriod\":{\"regular\":{\"start\":%lld,\"end\":%lld,\"gmtoffset\":-18000}}},"
                     "\"timestamp\":[%lld,%lld],\"indicators\":{\"quote\":[{\"close\":[99.5,101]}]}}],\"error\":null}}",
                     zone, (long long)last, (long long)open, (long long)close, (long long)open + 1800, (long long)last);
    *s = (stock_t){};
    snprintf(s->symbol, sizeof s->symbol, "%s", symbol);
    assert(yahoo_parse_day(reply, (size_t)n, now, true, s) == YAHOO_OK);
    return s->session;
}

static void check_special_days(void)
{
    static const char NEW_YORK[] = "America/New_York", TORONTO[] = "America/Toronto";
    constexpr int64_t HOUR = 3600;
    const int64_t eve = (int64_t)yahoo_days_from_civil(2026, 12, 24) * 86400 + 5 * HOUR;   /* midnight in New York */
    const int64_t open = eve + 9 * HOUR + 1800, one = eve + 13 * HOUR, four = eve + 16 * HOUR;
    stock_t s;

    /* 24 December 2026 as Yahoo gave it: the right close for New York, 16:00 for Toronto. */
    assert(special("AAPL", NEW_YORK, open, one, one - 1, one - 60, &s) == STOCK_REGULAR);
    assert(s.hours.early && s.hours.close == 13 * 60 && s.hours.after == 17 * 60 && s.traded_at == one - 1);
    assert(special("AAPL", NEW_YORK, open, one, one, one + 60, &s) == STOCK_AFTER);
    assert(special("AAPL", NEW_YORK, open, one, one, eve + 18 * HOUR, &s) == STOCK_CLOSED);
    assert(special("AAPL", NEW_YORK, open, one, one, eve + 21 * HOUR, &s) == STOCK_CLOSED);   /* no overnight before Christmas */
    assert(special("RY.TO", TORONTO, open, four, one - 1, one - 60, &s) == STOCK_REGULAR && s.hours.early);
    assert(special("RY.TO", TORONTO, open, four, one, one + 60, &s) == STOCK_CLOSED && s.hours.close == 13 * 60);

    /* A holiday, also when the reply takes it for a trading day; the chart keeps the hours of the day it draws. */
    const int64_t day = 24 * HOUR;
    assert(special("AAPL", NEW_YORK, open, one, one, eve + day + 12 * HOUR, &s) == STOCK_CLOSED && s.hours.close == 13 * 60);
    assert(special("RY.TO", TORONTO, open + 4 * day, four + 4 * day, one, eve + 4 * day + 12 * HOUR, &s) == STOCK_CLOSED);
    assert(special("AAPL", NEW_YORK, open + 4 * day, four + 4 * day, eve + 4 * day + 11 * HOUR, eve + 4 * day + 12 * HOUR, &s) == STOCK_REGULAR);
    assert(!s.hours.early && s.hours.close == 16 * 60 && s.hours.after == 20 * 60);

    /* A closure only the reply knows: no trading that day, or an earlier close than usual (Tuesday 5 January 2027). */
    const int64_t tue = eve + 12 * day;
    assert(special("AAPL", NEW_YORK, open + 11 * day, four + 11 * day, four + 11 * day, tue + 12 * HOUR, &s) == STOCK_CLOSED);
    assert(special("AAPL", NEW_YORK, open + 12 * day, tue + 14 * HOUR, tue + 11 * HOUR, tue + 12 * HOUR, &s) == STOCK_REGULAR);
    assert(s.hours.early && s.hours.close == 14 * 60);

    /* A listing elsewhere has the hours of the reply, and no others. */
    assert(special("VOD.L", "Europe/London", tue + 3 * HOUR, tue + 11 * HOUR + 1800, tue + 10 * HOUR, tue + 10 * HOUR, &s) == STOCK_REGULAR);
    assert(s.hours.open == 3 * 60 && s.hours.close == 11 * 60 + 30 && !s.hours.early);
    assert(special("VOD.L", "Europe/London", tue + 3 * HOUR, tue + 11 * HOUR + 1800, tue + 11 * HOUR, tue + 21 * HOUR, &s) == STOCK_CLOSED);
}

static void check_errors(void)
{
    stock_t s = {.symbol = "AAPL", .have = true};
    static const char NOT_FOUND[] =
        "{\"chart\":{\"result\":null,\"error\":{\"code\":\"Not Found\",\"description\":\"No data found\"}}}";
    static const char NO_PRICE[] = "{\"chart\":{\"result\":[{\"meta\":{\"symbol\":\"X\"}}],\"error\":null}}";
    static const char EMPTY[] = "{\"chart\":{\"result\":[],\"error\":null}}";
    assert(yahoo_parse_day(NOT_FOUND, sizeof NOT_FOUND - 1, 0, true, &s) == YAHOO_API_ERROR);
    assert(yahoo_parse_day(NO_PRICE, sizeof NO_PRICE - 1, 0, true, &s) == YAHOO_NO_DATA);
    assert(yahoo_parse_day(EMPTY, sizeof EMPTY - 1, 0, true, &s) == YAHOO_NO_DATA);
    assert(yahoo_parse_day("<html>429</html>", 16, 0, true, &s) == YAHOO_BAD_JSON);
    assert(yahoo_parse_day("", 0, 0, true, &s) == YAHOO_BAD_JSON);
    size_t n = make("AAPL", true, CLOSE_TIME);
    assert(yahoo_parse_day(reply, n / 2, 0, true, &s) != YAHOO_OK);   /* cut off */
    assert(s.have && strcmp(s.symbol, "AAPL") == 0);                    /* a failure leaves the stock alone */
}

/* ---- the year call ---- */

static char year[48 * 1024];
static int32_t bar_day[300], bar_cents[300];
static int bars;

static size_t make_year(void)
{
    bars = 0;
    int32_t d0 = yahoo_days_from_civil(2025, 11, 3), d1 = yahoo_days_from_civil(2026, 11, 2);
    size_t o = (size_t)snprintf(year, sizeof year, "{\"chart\":{\"result\":[{\"meta\":{\"gmtoffset\":-18000},\"timestamp\":[");
    for (int32_t d = d0; d <= d1; d++) {
        int wd = (d + 4) % 7;
        if (wd == 0 || wd == 6) {
            continue;
        }
        bar_day[bars] = d;
        bar_cents[bars] = 10000 + bars * 10;
        o += (size_t)snprintf(year + o, sizeof year - o, "%s%lld", bars ? "," : "", (long long)d * 86400 + 14 * 3600 + 1800);
        bars++;
    }
    o += (size_t)snprintf(year + o, sizeof year - o, "],\"indicators\":{\"quote\":[{\"close\":[");
    for (int i = 0; i < bars; i++) {
        /* one bar with no close, as Yahoo sends on a holiday */
        if (i == 100) {
            o += (size_t)snprintf(year + o, sizeof year - o, "%snull", i ? "," : "");
        } else {
            o += (size_t)snprintf(year + o, sizeof year - o, "%s%d.%02d", i ? "," : "", bar_cents[i] / 100, bar_cents[i] % 100);
        }
    }
    o += (size_t)snprintf(year + o, sizeof year - o, "]}]}}],\"error\":null}}");
    return o;
}

static void check_year(void)
{
    stock_t s;
    static stock_history_t h;
    size_t n = make_year();
    assert(bars > 240 && bars < 270);

    /* The reply has no close for bar 100, so the parser sees the arrays without it. */
    int32_t day[300], c[300];
    int m = 0;
    for (int i = 0; i < bars; i++) {
        if (i != 100) {
            day[m] = bar_day[i];
            c[m++] = bar_cents[i];
        }
    }
    int k = m - 1;   /* 2026-11-02, the day of the last regular trade */
    int j3 = -1, jy = -1, jp = -1;
    for (int i = 0; i < m; i++) {
        j3 = day[i] <= yahoo_days_from_civil(2026, 8, 2) ? i : j3;
        jy = day[i] < yahoo_days_from_civil(2026, 1, 1) ? i : jy;
        jp = day[i] < yahoo_days_from_civil(2026, 11, 2) ? i : jp;
    }

    /* Regular hours: the close block is the previous close, so it needs the year for its own change. */
    assert(parse("AAPL", true, T_REGULAR, T_REGULAR, true, &s) == YAHOO_OK);
    assert(yahoo_parse_year(year, n, &s, nullptr) == YAHOO_OK);
    assert(s.ret_5d.valid && s.ret_5d.v == stocks_pct_of(c[k], c[k - 5]).v);
    assert(s.ret_3m.valid && s.ret_3m.v == stocks_pct_of(c[k], c[j3]).v);
    assert(s.ret_ytd.valid && s.ret_ytd.v == stocks_pct_of(c[k], c[jy]).v);
    assert(s.ref_pct.valid && s.ref_pct.v == stocks_pct_of(c[jp], c[jp - 1]).v);
    assert(s.price.v == 33832);   /* the day's numbers are untouched */

    /* After hours the close block already has its change; the year call leaves it alone. */
    assert(parse("AAPL", true, CLOSE_TIME, T_POST, true, &s) == YAHOO_OK);
    assert(yahoo_parse_year(year, n, &s, nullptr) == YAHOO_OK && s.ref_pct.v == -183 && s.ret_5d.valid);

    /* Without the day first there is nothing to anchor the returns to. */
    stock_t blank = {.symbol = "AAPL"};
    assert(yahoo_parse_year(year, n, &blank, nullptr) == YAHOO_NO_DATA && !blank.ret_5d.valid);

    /* A short history gives only the returns it can: 3 bars means no 5D and no 3M. */
    static const char SHORT[] =
        "{\"chart\":{\"result\":[{\"meta\":{\"gmtoffset\":-18000},\"timestamp\":[1793197800,1793284200,1793543400],"
        "\"indicators\":{\"quote\":[{\"close\":[100.0,101.0,102.0]}]}}],\"error\":null}}";
    assert(parse("AAPL", true, T_REGULAR, T_REGULAR, true, &s) == YAHOO_OK);
    assert(yahoo_parse_year(SHORT, sizeof SHORT - 1, &s, &h) == YAHOO_OK);
    assert(!s.ret_5d.valid && !s.ret_3m.valid && !s.ret_ytd.valid);
    assert(strcmp(h.symbol, "AAPL") == 0 && h.count == 3 && h.close[0] == 10000 && h.close[2] == 10200);
    size_t from = 9, len = 9;
    bool full = true;
    for (stock_period_t p = STOCK_PERIOD_5D; p <= STOCK_PERIOD_52W; p++) {   /* short: all there is, and said so */
        assert(stocks_history_window(&h, p, &from, &len, &full) && from == 0 && len == 3 && !full);
    }

    assert(yahoo_parse_year("nope", 4, &s, &h) == YAHOO_BAD_JSON && h.count == 3);   /* untouched */

    /* The whole year, with its gap: one close for every bar that had one, each with its day. */
    n = make_year();
    assert(parse("AAPL", true, T_REGULAR, T_REGULAR, true, &s) == YAHOO_OK);
    assert(yahoo_parse_year(year, n, &s, &h) == YAHOO_OK && h.count == m);
    assert(h.day[0] == day[0] && h.day[100] == day[100] && h.day[m - 1] == day[k] && h.close[100] == c[100]);
    assert(stocks_history_window(&h, STOCK_PERIOD_5D, &from, &len, &full) && from == (size_t)m - 6 && len == 6 && full);
    assert(stocks_history_window(&h, STOCK_PERIOD_3M, &from, &len, &full) && from == (size_t)j3 && from + len == (size_t)m && full);
    size_t three = from;
    assert(stocks_history_window(&h, STOCK_PERIOD_6M, &from, &len, &full) && from < three && full);
    assert(h.day[from] <= yahoo_days_from_civil(2026, 5, 2) && h.day[from + 1] > yahoo_days_from_civil(2026, 5, 2));
    assert(stocks_history_window(&h, STOCK_PERIOD_52W, &from, &len, &full) && from == 0 && len == (size_t)m && full);
    static const stock_history_t NONE;
    assert(!stocks_history_window(&NONE, STOCK_PERIOD_5D, &from, &len, &full));
}

int main(void)
{
    check_urls();
    check_calendar();
    check_sessions();
    check_special_days();
    check_errors();
    check_year();

    yahoo_caps_t us = yahoo_caps(MARKET_US), ca = yahoo_caps(MARKET_TORONTO);
    assert(us.extended_hours && us.overnight && us.intraday_series && us.returns);
    assert(!ca.extended_hours && !ca.overnight && ca.intraday_series && ca.returns);

    printf("test_yahoo: ok\n");
    return 0;
}
