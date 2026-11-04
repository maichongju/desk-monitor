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

/* How often a stock's day call repeats: every minute while its market is trading in any session (overnight
 * included), the user's interval (1, 5 or 15 minutes) when it is closed. */
static uint32_t interval_for(const stocks_fetch_t *f, int i)
{
    bool trading = f->rec.s[i].have && f->rec.s[i].session != STOCK_CLOSED;
    return trading && f->refresh_ms > STOCKS_TRADING_REFRESH_MS ? STOCKS_TRADING_REFRESH_MS : f->refresh_ms;
}

/* Index of the call to make: a symbol never fetched first, then the day call most overdue, then the year
 * call of the focused stock. -1 when idle. */
static int pick(const stocks_fetch_t *f, uint32_t now, bool *year)
{
    int best = -1;
    bool best_new = false;
    uint32_t best_age = 0;
    for (int i = 0; i < f->rec.count; i++) {
        bool is_new = !f->slot[i].day_done;
        uint32_t age = now - f->slot[i].day_ms;
        if (!is_new && age < interval_for(f, i)) {
            continue;
        }
        if (best < 0 || (is_new && !best_new) || (!is_new && !best_new && age > best_age)) {
            best = i;
            best_new = is_new;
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
        bool wanted = f->focus[0] != '\0' ? strcmp(f->rec.s[i].symbol, f->focus) == 0 : i == 0;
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
    if (yahoo_url_day(url, sizeof url, s->symbol) == 0) {
        LOG_E("%s: url does not fit", s->symbol);
        f->slot[i].day_done = true;
        f->slot[i].day_ms = now;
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
