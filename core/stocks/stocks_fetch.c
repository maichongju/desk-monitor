#define LOG_TAG "stocks"

#include "stocks/stocks_fetch.h"

#include <stdio.h>
#include <string.h>

#include "base/lockutil.h"
#include "base/logger.h"
#include "base/scheduler.h"
#include "stocks/market_days.h"

static uint32_t now_ms(const stocks_fetch_t *f)
{
    return f->clock->now_ms(f->clock->ctx);
}

static int64_t now_unix(const stocks_fetch_t *f)
{
    return f->clock->unix_s != nullptr ? f->clock->unix_s(f->clock->ctx) : 0;
}

/* The stock the page shows: the selected one, or the first while nothing is selected. */
static bool is_focus(const stocks_fetch_t *f, int i)
{
    return f->focus[0] != '\0' ? strcmp(f->rec.s[i].symbol, f->focus) == 0 : i == 0;
}

/* The cached closes of `symbol`, or nullptr. */
static stock_history_t *history_of(stocks_fetch_t *f, const char *symbol)
{
    for (int i = 0; i < STOCKS_MAX; i++) {
        if (strcmp(f->history[i].symbol, symbol) == 0) {
            return &f->history[i];
        }
    }
    return nullptr;
}

/* Puts the closes of the selected stock into the record. */
static void show_history(stocks_fetch_t *f)
{
    f->rec.history = (stock_history_t){};
    for (int i = 0; i < f->rec.count; i++) {
        if (is_focus(f, i)) {
            const stock_history_t *h = history_of(f, f->rec.s[i].symbol);
            if (h != nullptr) {
                f->rec.history = *h;
            }
            return;
        }
    }
}

static void publish(stocks_fetch_t *f)
{
    show_history(f);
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
    lock_take(f->lock);
    static stocks_rec_t next;   /* too big for the UI task's stack; only that task sets the list */
    next = (stocks_rec_t){};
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
    for (int i = 0; i < STOCKS_MAX; i++) {   /* drop the closes of symbols that left */
        bool listed = false;
        for (int k = 0; k < f->rec.count; k++) {
            listed = listed || strcmp(f->rec.s[k].symbol, f->history[i].symbol) == 0;
        }
        if (!listed) {
            f->history[i] = (stock_history_t){};
        }
    }
    memcpy(f->slot, slots, sizeof f->slot);
    bool kept = false;
    for (int i = 0; i < f->rec.count; i++) {
        kept = kept || f->rec.s[i].have;
    }
    show_history(f);
    /* Prices that stay are no newer because the list changed, so their age stays too. */
    if (!kept || !store_amend(f->store, STORE_STOCKS, &f->rec, sizeof f->rec)) {
        publish(f);
    }
    lock_give(f->lock);
}

void stocks_fetch_set_focus(stocks_fetch_t *f, const char *symbol)
{
    lock_take(f->lock);
    snprintf(f->focus, sizeof f->focus, "%s", symbol);
    char shown[STOCK_SYMBOL_MAX];
    memcpy(shown, f->rec.history.symbol, sizeof shown);
    show_history(f);
    /* The data is no newer for being selected, so its age stays. Nothing was published before the list was set. */
    if (strcmp(shown, f->rec.history.symbol) != 0) {
        (void)store_amend(f->store, STORE_STOCKS, &f->rec, sizeof f->rec);
    }
    lock_give(f->lock);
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
    lock_take(f->lock);
    if (f->extended != extended) {
        f->extended = extended;
        make_all_due(f);
    }
    lock_give(f->lock);
}

void stocks_fetch_set_refresh(stocks_fetch_t *f, uint32_t refresh_ms)
{
    lock_take(f->lock);
    if (refresh_ms > 0 && f->refresh_ms != refresh_ms) {
        f->refresh_ms = refresh_ms;
        make_all_due(f);
    }
    lock_give(f->lock);
}

void stocks_fetch_force(stocks_fetch_t *f)
{
    lock_take(f->lock);
    make_all_due(f);
    for (int i = 0; i < f->rec.count; i++) {
        if (is_focus(f, i)) {
            f->slot[i].year_done = false;
        }
    }
    lock_give(f->lock);
}

bool stocks_fetch_pending(stocks_fetch_t *f)
{
    lock_take(f->lock);
    bool pending = false;
    for (int i = 0; i < f->rec.count; i++) {
        pending = pending || !f->slot[i].day_done || (is_focus(f, i) && f->rec.s[i].have && !f->slot[i].year_done);
    }
    lock_give(f->lock);
    return pending;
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

/* One request. Only the worker touches the reply buffer, so no lock is held here. A 404 is about the symbol
 * (NET_NOT_FOUND); anything else that is not a reply is the network or the service. */
static net_result_t get(stocks_fetch_t *f, const char *url, const char *symbol)
{
    f->len = 0;
    f->overflow = false;
    hal_http_req_t req = {.url = url, .headers = yahoo_headers(), .timeout_ms = STOCKS_HTTP_TIMEOUT_MS,
                          .cancelled = sched_cancelled};
    hal_http_result_t res = f->http->get(f->http->ctx, &req, collect, f);
    net_result_t r = net_from_http(res);
    if (r.status == NET_NOT_FOUND) {
        LOG_W("%s: not found", symbol);
    } else if (r.status == NET_CANCELLED) {
        LOG_I("%s: fetch dropped: not needed any more", symbol);
    } else if (r.status != NET_OK) {
        LOG_W("%s: fetch failed: %s (status %d)", symbol, net_status_name(r.status), res.status);
    }
    return r;
}

/* Milliseconds until the market of `s` next enters a session that counts (any session with the extended switch on, the regular
 * one without it), in the exchange's own time. 0 when the calendar says that one is on now (the reply says closed) or when the
 * time or the offset is unknown, so the caller falls back to the user's interval; UINT32_MAX when none starts before
 * STOCKS_CLOSED_MAX_MS, the longest anyone waits. */
static uint32_t ms_until_open(const stocks_fetch_t *f, const stock_t *s)
{
    int64_t unix_s = now_unix(f);
    if (unix_s <= 0 || s->gmtoff == 0) {
        return 0;
    }
    stock_market_t market = stocks_market(s->symbol);
    int64_t local = unix_s + s->gmtoff;
    int64_t slot_start = local - local % (STOCK_SLOT_MIN * 60);
    for (int k = 0; k <= (int)(STOCKS_CLOSED_MAX_MS / 60'000) / STOCK_SLOT_MIN; k++) {
        int64_t t = slot_start + (int64_t)k * STOCK_SLOT_MIN * 60;
        int32_t day = (int32_t)(t / 86400);
        market_hours_t h = market_hours(market, day);
        stock_session_t ses = market_session(market, &h, day, (int)(t % 86400 / 60));
        if (ses != STOCK_CLOSED && (f->extended || ses == STOCK_REGULAR)) {
            return k == 0 ? 0 : (uint32_t)((t - local) * 1000);
        }
    }
    return UINT32_MAX;
}

/* The market of `s` should be open, but none of the stocks on the list that trade there has traded for STOCKS_QUIET_S: it has
 * closed, and neither the calendar nor the provider knew. One stock alone may just be traded rarely. */
static bool gone_quiet(const stocks_fetch_t *f, const stock_t *s)
{
    int64_t now = now_unix(f);
    if (s->session != STOCK_REGULAR || now <= 0 || s->traded_at == 0) {
        return false;
    }
    int64_t local = now + s->gmtoff;
    int64_t newest = now - (local % 86400 - s->hours.open * 60);   /* since the opening */
    for (int i = 0; i < f->rec.count; i++) {
        const stock_t *other = &f->rec.s[i];
        bool there = other->have && stocks_market(other->symbol) == stocks_market(s->symbol) && other->gmtoff == s->gmtoff &&
                     other->hours.open == s->hours.open;
        if (there && other->traded_at > newest) {
            newest = other->traded_at;
        }
    }
    return now - newest > STOCKS_QUIET_S;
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
            (!f->slot[i].year_done || now - f->slot[i].year_ms >= f->slot[i].year_wait_ms)) {
            *year = true;
            return i;
        }
    }
    return -1;
}

static int find_symbol(const stocks_fetch_t *f, const char *symbol)
{
    for (int i = 0; i < f->rec.count; i++) {
        if (strcmp(f->rec.s[i].symbol, symbol) == 0) {
            return i;
        }
    }
    return -1;
}

/* True when a failed request may be this symbol's own trouble. No connection, a rate limit and a cancelled run are
 * the device's or the whole service's. */
static bool may_be_the_symbol(net_status_t status)
{
    return status != NET_NO_CONNECTION && status != NET_RATE_LIMITED && status != NET_CANCELLED;
}

/* The call failed: this symbol waits, so the next run asks for another. Its data stays. A day call with no other
 * symbol to ask for is left due: waiting would only make idle runs, which count as success and undo the scheduler's
 * back-off. The lock is held. */
static void hold_back(stocks_fetch_t *f, int i, bool year, uint32_t now)
{
    if (year) {
        f->slot[i].year_done = true;
        f->slot[i].year_ms = now;
        f->slot[i].year_wait_ms = STOCKS_FAILED_RETRY_MS;
    } else if (f->rec.count > 1) {
        f->slot[i].day_done = true;
        f->slot[i].day_ms = now;
        f->slot[i].day_wait_ms = STOCKS_FAILED_RETRY_MS;
    }
}

/* The day reply (or the lack of one) goes into the symbol's record. The lock is held. */
static net_result_t apply_day(stocks_fetch_t *f, int i, uint32_t now, net_result_t got)
{
    stock_t *s = &f->rec.s[i];
    stock_t fresh = *s;
    yahoo_status_t st = got.status == NET_OK ? yahoo_parse_day(f->reply, f->len, now_unix(f), f->extended, &fresh)
                                             : YAHOO_API_ERROR;
    if (st == YAHOO_BAD_JSON) {
        LOG_W("%s: reply cut off (%zu bytes)", s->symbol, f->len);
        hold_back(f, i, false, now);
        return (net_result_t){.status = NET_BAD_REPLY, .http_code = got.http_code};   /* the data on screen stays */
    }
    f->slot[i].day_done = true;
    f->slot[i].day_ms = now;
    if (st != YAHOO_OK) {
        LOG_W("%s: no quote (parser status %d)", s->symbol, (int)st);
        *s = (stock_t){};
        snprintf(s->symbol, sizeof s->symbol, "%s", fresh.symbol);   /* shown as unavailable until the next try */
        f->slot[i].day_wait_ms = f->refresh_ms;
        publish(f);
        return got;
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
    if (gone_quiet(f, s)) {
        s->session = STOCK_CLOSED;
    }
    f->slot[i].day_wait_ms = wait_after_day(f, i);
    publish(f);
    LOG_D("%s: %s %s", s->symbol, stocks_session_word(s->session), s->price.valid ? "ok" : "no price");
    return got;
}

static net_result_t apply_year(stocks_fetch_t *f, int i, uint32_t now, net_result_t got)
{
    stock_t *s = &f->rec.s[i];
    f->slot[i].year_done = true;
    f->slot[i].year_ms = now;
    f->slot[i].year_wait_ms = STOCKS_YEAR_REFRESH_MS;
    /* The stock's own entry, else a free one: there are as many as the list holds. */
    stock_history_t *history = history_of(f, s->symbol);
    if (history == nullptr) {
        history = history_of(f, "");
    }
    if (got.status == NET_OK && yahoo_parse_year(f->reply, f->len, s, history) == YAHOO_OK) {
        publish(f);
    } else {
        LOG_W("%s: year reply not usable", s->symbol);
    }
    return got;
}

net_result_t stocks_fetch_run(void *user)
{
    stocks_fetch_t *f = user;
    uint32_t now = now_ms(f);

    /* Decide what to ask under the lock, then ask without it: the list may change while the request is out. */
    lock_take(f->lock);
    bool year;
    int i = pick(f, now, &year);
    char symbol[STOCK_SYMBOL_MAX] = "";
    bool extended = f->extended;
    if (i >= 0) {
        snprintf(symbol, sizeof symbol, "%s", f->rec.s[i].symbol);
    }
    lock_give(f->lock);
    if (i < 0) {
        return net_result(NET_OK);
    }

    char url[YAHOO_URL_MAX];
    size_t n = year ? yahoo_url_year(url, sizeof url, symbol) : yahoo_url_day(url, sizeof url, symbol, extended);
    net_result_t got = net_result(NET_OK);
    if (n != 0) {
        got = get(f, url, symbol);
        if (!net_succeeded(got)) {
            if (may_be_the_symbol(got.status)) {
                lock_take(f->lock);
                int at = find_symbol(f, symbol);
                if (at >= 0) {
                    hold_back(f, at, year, now);
                }
                lock_give(f->lock);
            }
            return got;
        }
    } else {
        LOG_E("%s: url does not fit", symbol);
    }

    lock_take(f->lock);
    i = find_symbol(f, symbol);
    net_result_t out = got;
    if (i < 0) {
        out = net_result(NET_OK);   /* the symbol left the list while we asked: nothing to keep */
    } else if (n == 0) {   /* nothing to ask about: mark it done so the pick moves on */
        if (year) {
            f->slot[i].year_done = true;
            f->slot[i].year_ms = now;
            f->slot[i].year_wait_ms = STOCKS_YEAR_REFRESH_MS;
        } else {
            f->slot[i].day_done = true;
            f->slot[i].day_ms = now;
            f->slot[i].day_wait_ms = f->refresh_ms;
        }
    } else {
        out = year ? apply_year(f, i, now, got) : apply_day(f, i, now, got);
    }
    lock_give(f->lock);
    return out;
}
