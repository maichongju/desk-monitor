#define LOG_TAG "stocks"

#include "stocks/stocks_fetch.h"

#include <stdio.h>
#include <string.h>

#include "base/logger.h"

static uint32_t now_ms(const stocks_fetch_t *f)
{
    return f->clock->now_ms(f->clock->ctx);
}

static int64_t now_unix(const stocks_fetch_t *f)
{
    return f->clock->unix_s != nullptr ? f->clock->unix_s(f->clock->ctx) : 0;
}

static void publish(stocks_fetch_t *f)
{
    if (!store_publish(f->store, STORE_STOCKS, &f->rec, sizeof f->rec, SRC_LIVE, now_ms(f))) {
        LOG_E("cannot publish the record");
    }
}

void stocks_fetch_init(stocks_fetch_t *f, const hal_http_t *http, const hal_clock_t *clock, store_t *store)
{
    memset(f, 0, sizeof *f);
    f->http = http;
    f->clock = clock;
    f->store = store;
    f->extended = true;
    f->refresh_ms = STOCKS_REFRESH_DEFAULT_MS;
}

void stocks_fetch_set_list(stocks_fetch_t *f, const char *const *symbols, size_t count)
{
    stocks_rec_t next = {};
    typeof(f->slot) slots = {};
    for (size_t i = 0; i < count && next.count < STOCKS_MAX; i++) {
        char sym[STOCK_SYMBOL_MAX];
        snprintf(sym, sizeof sym, "%s", symbols[i]);
        if (!stocks_symbol_normalize(sym)) {
            continue;
        }
        int at = next.count++;
        snprintf(next.s[at].symbol, sizeof next.s[at].symbol, "%s", sym);
        for (int k = 0; k < f->rec.count; k++) {
            if (strcmp(f->rec.s[k].symbol, sym) == 0) {
                next.s[at] = f->rec.s[k];
                slots[at] = f->slot[k];
                break;
            }
        }
    }
    f->rec = next;
    memcpy(f->slot, slots, sizeof f->slot);
    publish(f);
}

void stocks_fetch_set_focus(stocks_fetch_t *f, const char *symbol)
{
    snprintf(f->focus, sizeof f->focus, "%s", symbol);
}

/* Every symbol is due at once; the data on screen stays until the new reply replaces it. */
static void make_all_due(stocks_fetch_t *f)
{
    for (int i = 0; i < STOCKS_MAX; i++) {
        f->slot[i].day_done = false;
    }
}

void stocks_fetch_set_extended(stocks_fetch_t *f, bool extended)
{
    if (f->extended != extended) {
        f->extended = extended;
        make_all_due(f);
    }
}

void stocks_fetch_set_refresh(stocks_fetch_t *f, uint32_t refresh_ms)
{
    if (refresh_ms > 0 && f->refresh_ms != refresh_ms) {
        f->refresh_ms = refresh_ms;
        make_all_due(f);
    }
}

const session_row_t *stocks_sessions(stock_market_t market, size_t *count)
{
    return yahoo_sessions(market, count);
}

uint8_t stocks_trend_sessions(stock_market_t market)
{
    return yahoo_trend_sessions(market);
}

static bool collect(void *user, const void *data, size_t len)
{
    stocks_fetch_t *f = user;
    if (len > sizeof f->reply - f->len) {
        f->overflow = true;
        return false;
    }
    memcpy(f->reply + f->len, data, len);
    f->len += len;
    return true;
}

static const char *describe(hal_http_err_t err)
{
    switch (err) {
    case HAL_HTTP_OK:          return "ok";
    case HAL_HTTP_ERR_NETWORK: return "no connection";
    case HAL_HTTP_ERR_TIMEOUT: return "timeout";
    case HAL_HTTP_ERR_STATUS:  return "server error";
    default:                   return "reply too big";
    }
}

typedef enum { GET_OK, GET_FAILED, GET_NOT_FOUND } get_t;

/* A 404 is about the symbol; anything else that is not a reply is the network or the service. */
static get_t get(stocks_fetch_t *f, const char *url, const char *symbol)
{
    f->len = 0;
    f->overflow = false;
    hal_http_req_t req = {.url = url, .headers = yahoo_headers(), .timeout_ms = STOCKS_HTTP_TIMEOUT_MS};
    hal_http_result_t res = f->http->get(f->http->ctx, &req, collect, f);
    if (res.err == HAL_HTTP_OK) {
        return GET_OK;
    }
    if (res.err == HAL_HTTP_ERR_STATUS && res.status == 404) {
        LOG_W("%s: not found", symbol);
        return GET_NOT_FOUND;
    }
    LOG_W("%s: fetch failed: %s (status %d)", symbol, describe(res.err), res.status);
    return GET_FAILED;
}

/* The stock the page shows: the selected one, or the first while nothing is selected. */
static bool is_focus(const stocks_fetch_t *f, int i)
{
    return f->focus[0] != '\0' ? strcmp(f->rec.s[i].symbol, f->focus) == 0 : i == 0;
}

/* Milliseconds until the market of `s` next enters a session that counts (any session with the extended
 * switch on, the regular one without it), read from the session table in the exchange's own time. 0 when
 * the table says a session is on now (a holiday: the reply says closed) or when the time or the offset
 * is unknown, so the caller falls back to the user's interval. */
static uint32_t ms_until_open(const stocks_fetch_t *f, const stock_t *s)
{
    int64_t unix_s = now_unix(f);
    if (unix_s <= 0 || s->gmtoff == 0) {
        return 0;
    }
    size_t n;
    const session_row_t *rows = yahoo_sessions(stocks_market(s->symbol), &n);
    int64_t local = unix_s + s->gmtoff;
    int64_t slot_start = local - local % (STOCK_SLOT_MIN * 60);
    for (int k = 0; k <= 8 * STOCK_SLOTS; k++) {   /* a week and a day covers any closure */
        int64_t t = slot_start + (int64_t)k * STOCK_SLOT_MIN * 60;
        int64_t day = t / 86400;
        int weekday = (int)((day + 4) % 7);   /* 1970-01-01 was a Thursday */
        int minute = (int)(t % 86400 / 60);
        stock_session_t ses = stocks_session_at(rows, n, weekday, minute);
        if (ses != STOCK_CLOSED && (f->extended || ses == STOCK_REGULAR)) {
            return k == 0 ? 0 : (uint32_t)((t - local) * 1000);
        }
    }
    return UINT32_MAX;
}

/* How long after a day call the next one is due. A market that is trading (any session, overnight
 * included) is asked every minute. A closed one holds still until its next session starts, but at least
 * the user's interval (1, 5 or 15 minutes) and at most STOCKS_CLOSED_MAX_MS, so the data never ages out. */
static uint32_t wait_after_day(const stocks_fetch_t *f, int i)
{
    const stock_t *s = &f->rec.s[i];
    if (!s->have) {
        return f->refresh_ms;
    }
    if (s->session != STOCK_CLOSED) {
        return f->refresh_ms > STOCKS_TRADING_REFRESH_MS ? STOCKS_TRADING_REFRESH_MS : f->refresh_ms;
    }
    uint32_t open = ms_until_open(f, s);
    uint32_t target = open < STOCKS_CLOSED_MAX_MS ? open : STOCKS_CLOSED_MAX_MS;
    return target > f->refresh_ms ? target : f->refresh_ms;
}

/* Index of the call to make: a symbol never fetched first (the focused one before the rest), then the day
 * call most overdue, then the year call of the focused stock. -1 when idle. */
static int pick(const stocks_fetch_t *f, uint32_t now, bool *year)
{
    int best = -1;
    int best_tier = 0;   /* 2 = never fetched and focused, 1 = never fetched, 0 = overdue */
    uint32_t best_age = 0;
    for (int i = 0; i < f->rec.count; i++) {
        bool is_new = !f->slot[i].day_done;
        uint32_t age = now - f->slot[i].day_ms;
        if (!is_new && age < f->slot[i].day_wait_ms) {
            continue;
        }
        int tier = is_new ? (is_focus(f, i) ? 2 : 1) : 0;
        if (best < 0 || tier > best_tier || (tier == 0 && best_tier == 0 && age > best_age)) {
            best = i;
            best_tier = tier;
            best_age = age;
        }
    }
    if (best >= 0) {
        *year = false;
        return best;
    }
    /* the year call is on demand: only for the stock the page shows, and only when its returns are missing
     * or a day old */
    for (int i = 0; i < f->rec.count; i++) {
        bool wanted = is_focus(f, i);
        if (wanted && f->rec.s[i].have &&
            (!f->slot[i].year_done || now - f->slot[i].year_ms >= STOCKS_YEAR_REFRESH_MS)) {
            *year = true;
            return i;
        }
    }
    return -1;
}

static bool run_day(stocks_fetch_t *f, int i, uint32_t now)
{
    stock_t *s = &f->rec.s[i];
    char url[YAHOO_URL_MAX];
    if (yahoo_url_day(url, sizeof url, s->symbol, f->extended) == 0) {
        LOG_E("%s: url does not fit", s->symbol);
        f->slot[i].day_done = true;
        f->slot[i].day_ms = now;
        f->slot[i].day_wait_ms = f->refresh_ms;
        return true;
    }
    get_t g = get(f, url, s->symbol);
    if (g == GET_FAILED) {
        return false;
    }
    stock_t fresh = *s;
    yahoo_status_t st = g == GET_OK ? yahoo_parse_day(f->reply, f->len, now_unix(f), f->extended, &fresh)
                                    : YAHOO_API_ERROR;
    if (st == YAHOO_BAD_JSON) {
        LOG_W("%s: reply cut off (%zu bytes)", s->symbol, f->len);
        return false;   /* try again after the back-off; the data on screen stays */
    }
    f->slot[i].day_done = true;
    f->slot[i].day_ms = now;
    if (st != YAHOO_OK) {
        LOG_W("%s: no quote (parser status %d)", s->symbol, (int)st);
        *s = (stock_t){};
        snprintf(s->symbol, sizeof s->symbol, "%s", fresh.symbol);   /* shown as unavailable until the next try */
        f->slot[i].day_wait_ms = f->refresh_ms;
        publish(f);
        return true;
    }
    /* Returns come from the year call; they stay valid for the same trading day. */
    if (s->have && s->close_day == fresh.close_day) {
        fresh.ret_5d = s->ret_5d;
        fresh.ret_3m = s->ret_3m;
        fresh.ret_ytd = s->ret_ytd;
        if (!fresh.ref_pct.valid) {
            fresh.ref_pct = s->ref_pct;
        }
    } else {
        f->slot[i].year_done = false;
    }
    *s = fresh;
    f->slot[i].day_wait_ms = wait_after_day(f, i);
    publish(f);
    LOG_I("%s: %s %s", s->symbol, stocks_session_word(s->session), s->price.valid ? "ok" : "no price");
    return true;
}

static bool run_year(stocks_fetch_t *f, int i, uint32_t now)
{
    stock_t *s = &f->rec.s[i];
    char url[YAHOO_URL_MAX];
    if (yahoo_url_year(url, sizeof url, s->symbol) == 0) {
        f->slot[i].year_done = true;
        f->slot[i].year_ms = now;
        return true;
    }
    get_t g = get(f, url, s->symbol);
    if (g == GET_FAILED) {
        return false;
    }
    f->slot[i].year_done = true;
    f->slot[i].year_ms = now;
    if (g == GET_OK && yahoo_parse_year(f->reply, f->len, s) == YAHOO_OK) {
        publish(f);
    } else {
        LOG_W("%s: year reply not usable", s->symbol);
    }
    return true;
}

bool stocks_fetch_run(void *user)
{
    stocks_fetch_t *f = user;
    uint32_t now = now_ms(f);
    bool year;
    int i = pick(f, now, &year);
    if (i < 0) {
        return true;
    }
    return year ? run_year(f, i, now) : run_day(f, i, now);
}
