#include "stocks/yahoo.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "base/json.h"
#include "place/place.h"
#include "stocks/market_days.h"

/* ---- declaration ---- */

yahoo_caps_t yahoo_caps(stock_market_t market)
{
    if (market == MARKET_TORONTO) {
        return (yahoo_caps_t){.intraday_series = true, .returns = true};
    }
    return (yahoo_caps_t){.extended_hours = true, .overnight = true, .intraday_series = true, .returns = true};
}

const char *const *yahoo_headers(void)
{
    static const char *const headers[] = {
        "User-Agent: SmartDashboard/0.1",
        nullptr};
    return headers;
}

/* The symbol with '^' written as %5E, the only character here that needs it. */
static bool put_symbol(char *dst, size_t cap, const char *symbol)
{
    char copy[STOCK_SYMBOL_MAX];
    if (strlen(symbol) >= sizeof copy) {
        return false;
    }
    strcpy(copy, symbol);
    if (!stocks_symbol_normalize(copy)) {
        return false;
    }
    size_t o = 0;
    for (const char *p = copy; *p != '\0'; p++) {
        const char *piece = *p == '^' ? "%5E" : (char[]){*p, '\0'};
        size_t n = strlen(piece);
        if (o + n >= cap) {
            return false;
        }
        memcpy(dst + o, piece, n);
        o += n;
    }
    dst[o] = '\0';
    return true;
}

static size_t make_url(char *buf, size_t cap, const char *symbol, const char *query)
{
    char sym[3 * STOCK_SYMBOL_MAX];
    if (!put_symbol(sym, sizeof sym, symbol)) {
        return 0;
    }
    int n = snprintf(buf, cap, "https://query1.finance.yahoo.com/v8/finance/chart/%s?%s", sym, query);
    return n > 0 && (size_t)n < cap ? (size_t)n : 0;
}

size_t yahoo_url_day(char *buf, size_t cap, const char *symbol, bool extended)
{
    /* The pre and post points are a third of the reply; ask for them only where they will be shown. */
    char norm[STOCK_SYMBOL_MAX];
    if (strlen(symbol) >= sizeof norm) {
        return 0;
    }
    strcpy(norm, symbol);
    bool with_ext = stocks_symbol_normalize(norm) && extended && yahoo_caps(stocks_market(norm)).extended_hours;
    return make_url(buf, cap, symbol, with_ext ? "interval=5m&range=1d&includePrePost=true" : "interval=5m&range=1d");
}

size_t yahoo_url_year(char *buf, size_t cap, const char *symbol)
{
    return make_url(buf, cap, symbol, "interval=1d&range=1y");
}

/* ---- calendar ---- */

/* Howard Hinnant's civil date algorithms. */
int32_t yahoo_days_from_civil(int y, int m, int d)
{
    y -= m <= 2;
    int era = (y >= 0 ? y : y - 399) / 400;
    int yoe = y - era * 400;
    int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

void yahoo_civil_from_days(int32_t z, int *y, int *m, int *d)
{
    z += 719468;
    int era = (z >= 0 ? z : z - 146096) / 146097;
    int doe = z - era * 146097;
    int yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    int mp = (5 * doy + 2) / 153;
    *d = doy - (153 * mp + 2) / 5 + 1;
    *m = mp + (mp < 10 ? 3 : -9);
    *y = yoe + era * 400 + (*m <= 2);
}

static int32_t floor_div(int64_t a, int32_t b)
{
    int64_t q = a / b;
    return (int32_t)(q - ((a % b != 0) && ((a < 0) != (b < 0))));
}

/* ---- field readers ---- */

static bool read_num(json_t obj, const char *key, double *out)
{
    return json_num(json_get(obj, key), out);
}

/* A price in cents; invalid when absent or not positive. */
static opt_i32_t read_cents(json_t obj, const char *key)
{
    double d;
    if (read_num(obj, key, &d) && d > 0 && d < 20'000'000.0) {
        return (opt_i32_t){.valid = true, .v = (int32_t)llround(d * 100.0)};
    }
    return (opt_i32_t){};
}

static bool read_time(json_t obj, const char *key, int64_t *out)
{
    double d;
    if (read_num(obj, key, &d) && d > 0) {
        *out = (int64_t)d;
        return true;
    }
    return false;
}

typedef struct {
    int64_t start, end;
    bool    ok;
} period_t;

static period_t read_period(json_t periods, const char *name)
{
    json_t p = json_get(periods, name);
    period_t r = {};
    r.ok = read_time(p, "start", &r.start) && read_time(p, "end", &r.end);
    return r;
}

static bool inside(const period_t *p, int64_t t)
{
    return p->ok && t >= p->start && t < p->end;
}

/* The first element of the chart result, or an error status. */
static yahoo_status_t open_result(const char *text, size_t len, json_t *meta, json_t *result)
{
    json_t root = json_parse(text, len);
    json_t chart = json_get(root, "chart");
    if (chart.p == nullptr) {
        return YAHOO_BAD_JSON;
    }
    if (json_present(json_get(chart, "error"))) {
        return YAHOO_API_ERROR;
    }
    *result = json_at(json_get(chart, "result"), 0);
    *meta = json_get(*result, "meta");
    return meta->p == nullptr ? YAHOO_NO_DATA : YAHOO_OK;
}

/* ---- day reply ---- */

/* The last point of the series inside [from, to), as cents, or invalid. */
static opt_i32_t last_point_in(json_t ts, json_t close, const period_t *p)
{
    opt_i32_t last = {};
    if (!p->ok) {
        return last;
    }
    for (size_t i = 0;; i++) {
        json_t t = json_at(ts, i);
        if (t.p == nullptr) {
            break;
        }
        double td, c;
        if (json_num(t, &td) && inside(p, (int64_t)td) && json_num(json_at(close, i), &c) && c > 0) {
            last = (opt_i32_t){.valid = true, .v = (int32_t)llround(c * 100.0)};
        }
    }
    return last;
}

static int32_t day_of(int64_t unix_s, int32_t off)
{
    return floor_div(unix_s + off, 86400);
}

static int minute_of(int64_t unix_s, int32_t off)
{
    return (int)(((unix_s + off) % 86400 + 86400) % 86400 / 60);
}

/* What is known about the trading days of a stock: the calendar of its exchange, and the regular hours the reply gives for one
 * day. The calendar knows holidays and short days, the reply a closure that nobody planned; the earlier close counts. Yahoo's
 * other hours are not used: on a short day it lets after hours run to 20:00 (they end at 17:00), and for Toronto it does not
 * know short days at all (seen 2026-12-24). A listing elsewhere, or one that trades around the clock, has only the reply. */
typedef struct {
    bool           calendar;
    stock_market_t market;      /* whose calendar */
    bool           told;        /* the reply has the regular hours of `day` */
    int32_t        day;
    int            open, close;
} trading_t;

static trading_t read_trading(json_t meta, const period_t *regular, int32_t off, const char *symbol)
{
    trading_t t = {.calendar = true, .market = stocks_market(symbol), .told = regular->ok && regular->end > regular->start};
    if (t.told) {
        t.day = day_of(regular->start, off);
        t.open = minute_of(regular->start, off);
        t.close = t.open + (int)((regular->end - regular->start) / 60);
        t.close = t.close > 24 * 60 ? 24 * 60 : t.close;
    }
    char zone[32];
    if (json_str(json_get(meta, "exchangeTimezoneName"), zone, sizeof zone) && zone[0] != '\0') {
        if (strcmp(zone, "America/Toronto") == 0) {
            t.market = MARKET_TORONTO;   /* also ".V" and the like */
        } else if (strcmp(zone, "America/New_York") == 0) {
            t.market = MARKET_US;
        } else {
            t.calendar = false;
        }
    }
    t.calendar = t.calendar && (!t.told || t.open == MARKET_OPENS);
    return t;
}

static market_hours_t hours_on(const trading_t *t, int32_t day)
{
    bool told = t->told && t->day == day;
    if (!t->calendar) {
        return told ? (market_hours_t){.pre = (uint16_t)t->open, .open = (uint16_t)t->open, .close = (uint16_t)t->close,
                                       .after = (uint16_t)t->close}
                    : (market_hours_t){};
    }
    market_hours_t h = market_hours(t->market, day);
    return told && h.close != 0 && t->close < h.close ? market_hours_until(t->market, t->close) : h;
}

yahoo_status_t yahoo_parse_day(const char *text, size_t len, int64_t now_unix, bool extended, stock_t *out)
{
    json_t meta, result;
    yahoo_status_t st = open_result(text, len, &meta, &result);
    if (st != YAHOO_OK) {
        return st;
    }
    opt_i32_t last_close = read_cents(meta, "regularMarketPrice");
    if (!last_close.valid) {
        return YAHOO_NO_DATA;
    }
    opt_i32_t prev_close = read_cents(meta, "previousClose");
    if (!prev_close.valid) {
        prev_close = read_cents(meta, "chartPreviousClose");
    }

    stock_t s = {};
    memcpy(s.symbol, out->symbol, sizeof s.symbol);
    if (!json_str(json_get(meta, "longName"), s.name, sizeof s.name) &&
        !json_str(json_get(meta, "shortName"), s.name, sizeof s.name)) {
        s.name[0] = '\0';
    }
    place_fold_ascii(s.name);
    if (!json_str(json_get(meta, "currency"), s.currency, sizeof s.currency) || s.currency[0] == '\0') {
        snprintf(s.currency, sizeof s.currency, "%s", stocks_default_currency(s.symbol));
    }
    s.have = true;
    s.day_low = read_cents(meta, "regularMarketDayLow");
    s.day_high = read_cents(meta, "regularMarketDayHigh");
    s.wk_low = read_cents(meta, "fiftyTwoWeekLow");
    s.wk_high = read_cents(meta, "fiftyTwoWeekHigh");

    json_t cur = json_get(meta, "currentTradingPeriod");
    period_t reg = read_period(cur, "regular");
    double gmt = 0;
    if (!json_num(json_get(json_get(cur, "regular"), "gmtoffset"), &gmt)) {
        (void)read_num(meta, "gmtoffset", &gmt);
    }
    int32_t off = (int32_t)gmt;
    s.gmtoff = off;
    int64_t last_trade = 0;
    (void)read_time(meta, "regularMarketTime", &last_trade);
    if (last_trade > 0) {
        s.close_day = day_of(last_trade, off);
        s.traded_at = last_trade;
    }

    stock_market_t market = stocks_market(s.symbol);
    yahoo_caps_t caps = yahoo_caps(market);
    json_t flag = json_get(meta, "hasPrePostMarketData");
    bool pre_post = caps.extended_hours && flag.n == 4 && memcmp(flag.p, "true", 4) == 0;
    opt_i32_t fullday = read_cents(meta, "fulldayPrice");

    /* Which session it is now. A day the reply does not call a trading day is none, whatever the calendar says. */
    trading_t trading = read_trading(meta, &reg, off, s.symbol);
    stock_session_t session = STOCK_CLOSED;
    period_t pre = {}, post = {};
    if (now_unix > 0) {
        int32_t today = day_of(now_unix, off);
        market_hours_t h = hours_on(&trading, today);
        session = market_session(trading.market, &h, today, minute_of(now_unix, off));
        int64_t midnight = (int64_t)today * 86400 - off;
        pre = (period_t){.start = midnight + h.pre * 60, .end = midnight + h.open * 60, .ok = true};
        post = (period_t){.start = midnight + h.close * 60, .end = midnight + h.after * 60, .ok = true};
        bool told = trading.told && trading.day == today;
        bool there = session == STOCK_REGULAR     ? told
                     : session == STOCK_OVERNIGHT ? trading.calendar && extended && caps.overnight && fullday.valid
                                                  : told && extended && pre_post;
        session = there ? session : STOCK_CLOSED;
    }
    s.session = session;

    json_t ts = json_get(result, "timestamp");
    json_t close = json_get(json_at(json_get(json_get(result, "indicators"), "quote"), 0), "close");

    /* The live price, and what its change is measured from. */
    opt_i32_t live = last_close;
    switch (session) {
    case STOCK_REGULAR:
        s.base = prev_close;
        break;
    case STOCK_PRE: {
        opt_i32_t p = last_point_in(ts, close, &pre);
        if (p.valid) {
            live = p;
        }
        /* The reply may still carry yesterday's close as the regular price. */
        s.base = (reg.ok && last_trade > 0 && last_trade < reg.start) ? last_close : prev_close;
        break;
    }
    case STOCK_AFTER: {
        opt_i32_t p = last_point_in(ts, close, &post);
        if (p.valid) {
            live = p;
        }
        s.base = last_close;
        break;
    }
    case STOCK_OVERNIGHT:
        live = fullday;
        s.base = last_close;
        break;
    default:
        s.base = prev_close;
        break;
    }
    s.price = live;
    if (live.valid && s.base.valid) {
        s.chg = (opt_i32_t){.valid = true, .v = live.v - s.base.v};
        s.pct = stocks_pct_of(live.v, s.base.v);
    }

    /* The close block. */
    if (s.base.valid && last_close.valid && s.base.v == last_close.v) {
        s.ref_price = last_close;
        s.ref_is_close = session == STOCK_AFTER || session == STOCK_OVERNIGHT;
        if (prev_close.valid) {
            s.ref_pct = stocks_pct_of(last_close.v, prev_close.v);
        }
    } else {
        s.ref_price = s.base;
    }

    /* The day's points, by 5-minute slot of the exchange day, and the hours of that day. */
    int32_t drawn = trading.told ? trading.day : day_of(last_trade, off);
    for (size_t i = 0; i < (size_t)STOCK_SLOTS * 2; i++) {
        double td, c;
        json_t t = json_at(ts, i);
        if (t.p == nullptr) {
            break;
        }
        if (json_num(t, &td) && json_num(json_at(close, i), &c) && c > 0) {
            int64_t local = (int64_t)td + off;
            int slot = (int)(((local % 86400) + 86400) % 86400 / (STOCK_SLOT_MIN * 60));
            s.series[slot] = (int32_t)llround(c * 100.0);
            drawn = day_of((int64_t)td, off);
        }
    }
    s.hours = hours_on(&trading, drawn);

    *out = s;
    return YAHOO_OK;
}

/* ---- year reply ---- */

constexpr int YEAR_MAX = 300;

yahoo_status_t yahoo_parse_year(const char *text, size_t len, stock_t *s, stock_history_t *history)
{
    json_t meta, result;
    yahoo_status_t st = open_result(text, len, &meta, &result);
    if (st != YAHOO_OK) {
        return st;
    }
    if (s->close_day == 0) {
        return YAHOO_NO_DATA;
    }
    double gmt = 0;
    (void)read_num(meta, "gmtoffset", &gmt);
    int32_t off = (int32_t)gmt;

    json_t ts = json_get(result, "timestamp");
    json_t close = json_get(json_at(json_get(json_get(result, "indicators"), "quote"), 0), "close");
    static int32_t day[YEAR_MAX], cents[YEAR_MAX];   /* one parse at a time; the net task owns this */
    int n = 0;
    for (size_t i = 0; n < YEAR_MAX; i++) {
        json_t t = json_at(ts, i);
        if (t.p == nullptr) {
            break;
        }
        double td, c;
        if (json_num(t, &td) && json_num(json_at(close, i), &c) && c > 0) {
            day[n] = floor_div((int64_t)td + off, 86400);
            cents[n] = (int32_t)llround(c * 100.0);
            n++;
        }
    }

    int cd = s->close_day;
    int k = -1;   /* the newest bar at or before the last regular trade */
    for (int i = 0; i < n && day[i] <= cd; i++) {
        k = i;
    }
    if (k < 0) {
        return YAHOO_NO_DATA;
    }
    int latest = cents[k];

    stock_t t = *s;
    t.ret_5d = (opt_i32_t){};
    t.ret_3m = (opt_i32_t){};
    t.ret_ytd = (opt_i32_t){};
    if (k >= 5) {
        t.ret_5d = stocks_pct_of(latest, cents[k - 5]);
    }
    int y, m, d;
    yahoo_civil_from_days(cd, &y, &m, &d);
    int ym = y, mm = m - 3;
    if (mm < 1) {
        mm += 12;
        ym--;
    }
    int32_t three_months = yahoo_days_from_civil(ym, mm, d < 28 ? d : 28);
    int32_t new_year = yahoo_days_from_civil(y, 1, 1);
    int j3 = -1, jy = -1;
    for (int i = 0; i <= k; i++) {
        if (day[i] <= three_months) {
            j3 = i;
        }
        if (day[i] < new_year) {
            jy = i;
        }
    }
    if (j3 >= 0) {
        t.ret_3m = stocks_pct_of(latest, cents[j3]);
    }
    if (jy >= 0) {
        t.ret_ytd = stocks_pct_of(latest, cents[jy]);
    }

    /* The close block when it shows the previous close: that day's own change. */
    if (!t.ref_pct.valid) {
        int j = -1;
        for (int i = 0; i < n && day[i] < cd; i++) {
            j = i;
        }
        if (j >= 1) {
            t.ref_pct = stocks_pct_of(cents[j], cents[j - 1]);
        }
    }
    *s = t;
    if (history != nullptr) {
        *history = (stock_history_t){};
        memcpy(history->symbol, s->symbol, sizeof history->symbol);
        for (int i = k + 1 > STOCK_HISTORY_MAX ? k + 1 - STOCK_HISTORY_MAX : 0; i <= k; i++) {
            if (day[i] >= 0 && day[i] <= UINT16_MAX) {
                history->day[history->count] = (uint16_t)day[i];
                history->close[history->count++] = cents[i];
            }
        }
    }
    return YAHOO_OK;
}
