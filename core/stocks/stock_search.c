#include "stocks/stock_search.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "base/json.h"
#include "place/place.h"
#include "stocks/yahoo.h"

/* ---- symbols this build can show ---- */

/* A normalized symbol on a supported market: US (letters, digits, '-') or Toronto (".TO" after the name). */
static bool supported(char *symbol)
{
    if (!stocks_symbol_normalize(symbol) || strchr(symbol, '^') != nullptr) {
        return false;
    }
    const char *dot = strchr(symbol, '.');
    return dot == nullptr || (dot > symbol && strcmp(dot, ".TO") == 0);
}

/* ---- request ---- */

size_t stock_search_url(char *buf, size_t cap, const char *query)
{
    static const char PREFIX[] = "https://query1.finance.yahoo.com/v1/finance/search?quotesCount=10&newsCount=0"
                                 "&listsCount=0&enableFuzzyQuery=false&q=";
    if (query == nullptr) {
        return 0;
    }
    while (isspace((unsigned char)*query)) {
        query++;
    }
    size_t n = strlen(query);
    if (n > STOCK_SEARCH_QUERY_MAX) {
        n = STOCK_SEARCH_QUERY_MAX;
    }
    while (n > 0 && isspace((unsigned char)query[n - 1])) {
        n--;
    }
    if (n == 0 || cap < sizeof PREFIX) {
        return 0;
    }

    size_t at = sizeof PREFIX - 1;
    memcpy(buf, PREFIX, at);
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)query[i];
        bool plain = isalnum(c) && c < 0x80;
        plain = plain || c == '-' || c == '.' || c == '_' || c == '~';
        if (at + (plain ? 1 : 3) >= cap) {
            return 0;
        }
        if (plain) {
            buf[at++] = (char)c;
        } else {
            at += (size_t)snprintf(buf + at, cap - at, "%%%02X", c);
        }
    }
    buf[at] = '\0';
    return at;
}

/* ---- replies ---- */

static void copy_name(json_t item, stock_match_t *m)
{
    if (!json_str(json_get(item, "shortname"), m->name, sizeof m->name) || m->name[0] == '\0') {
        (void)json_str(json_get(item, "longname"), m->name, sizeof m->name);
    }
    place_fold_ascii(m->name);
}

stock_search_status_t stock_search_parse(const char *text, size_t len, stock_match_t *out, size_t max, size_t *count)
{
    *count = 0;
    json_t root = json_parse(text, len);
    if (root.p == nullptr || root.p[0] != '{') {
        return STOCK_SEARCH_BAD_REPLY;
    }
    json_t quotes = json_get(root, "quotes");
    if (quotes.p == nullptr) {
        return json_get(root, "finance").p != nullptr ? STOCK_SEARCH_BAD_REPLY : STOCK_SEARCH_NO_MATCH;
    }
    size_t n = json_len(quotes);
    for (size_t i = 0; i < n && *count < max; i++) {
        json_t item = json_at(quotes, i);
        char type[16];
        if (!json_str(json_get(item, "quoteType"), type, sizeof type) ||
            (strcmp(type, "EQUITY") != 0 && strcmp(type, "ETF") != 0)) {
            continue;
        }
        stock_match_t m = {};
        if (!json_str(json_get(item, "symbol"), m.symbol, sizeof m.symbol) || !supported(m.symbol)) {
            continue;
        }
        bool dup = false;
        for (size_t k = 0; k < *count; k++) {
            dup = dup || strcmp(out[k].symbol, m.symbol) == 0;
        }
        if (dup) {
            continue;
        }
        copy_name(item, &m);
        out[(*count)++] = m;
    }
    return *count > 0 ? STOCK_SEARCH_OK : STOCK_SEARCH_NO_MATCH;
}

stock_search_status_t stock_search_parse_check(const char *text, size_t len, const char *symbol, stock_match_t *out)
{
    json_t root = json_parse(text, len);
    if (root.p == nullptr || root.p[0] != '{') {
        return STOCK_SEARCH_BAD_REPLY;
    }
    json_t chart = json_get(root, "chart");
    if (chart.p == nullptr) {
        return STOCK_SEARCH_BAD_REPLY;
    }
    json_t meta = json_get(json_at(json_get(chart, "result"), 0), "meta");
    double price;
    if (meta.p == nullptr || !json_num(json_get(meta, "regularMarketPrice"), &price) || !(price > 0.0)) {
        return STOCK_SEARCH_NO_MATCH;   /* an error reply, or a symbol with no price */
    }
    stock_match_t m = {};
    snprintf(m.symbol, sizeof m.symbol, "%s", symbol);
    if (!json_str(json_get(meta, "longName"), m.name, sizeof m.name) || m.name[0] == '\0') {
        (void)json_str(json_get(meta, "shortName"), m.name, sizeof m.name);
    }
    place_fold_ascii(m.name);
    *out = m;
    return STOCK_SEARCH_OK;
}

/* ---- calls ---- */

static bool collect(void *user, const void *data, size_t len)
{
    stock_search_net_t *n = user;
    if (len > sizeof n->reply - n->len) {
        n->overflow = true;
        return false;
    }
    memcpy(n->reply + n->len, data, len);
    n->len += len;
    return true;
}

/* GET `url`; OK when a reply is in n->reply. A 404 is the service saying the symbol does not exist. */
static stock_search_status_t fetch(stock_search_net_t *n, const char *url)
{
    n->len = 0;
    n->overflow = false;
    hal_http_req_t req = {.url = url, .headers = yahoo_headers(), .timeout_ms = STOCK_SEARCH_HTTP_TIMEOUT_MS};
    hal_http_result_t res = n->http->get(n->http->ctx, &req, collect, n);
    if (res.err == HAL_HTTP_ERR_ABORTED && n->overflow) {
        return STOCK_SEARCH_BAD_REPLY;
    }
    if (res.err == HAL_HTTP_ERR_STATUS && res.status == 404) {
        return STOCK_SEARCH_NO_MATCH;
    }
    return res.err == HAL_HTTP_OK ? STOCK_SEARCH_OK : STOCK_SEARCH_NETWORK;
}

stock_search_status_t stock_search_find(stock_search_net_t *n, const char *query, stock_match_t *out, size_t max,
                                        size_t *count)
{
    *count = 0;
    char url[STOCK_SEARCH_URL_MAX];
    if (stock_search_url(url, sizeof url, query) == 0) {
        return STOCK_SEARCH_BAD_QUERY;
    }
    stock_search_status_t st = fetch(n, url);
    return st == STOCK_SEARCH_OK ? stock_search_parse(n->reply, n->len, out, max, count) : st;
}

stock_search_status_t stock_search_check(stock_search_net_t *n, const char *symbol, stock_match_t *out)
{
    char sym[STOCK_SYMBOL_MAX];
    if (symbol == nullptr || strlen(symbol) >= sizeof sym) {
        return STOCK_SEARCH_BAD_QUERY;
    }
    strcpy(sym, symbol);
    if (!supported(sym)) {
        return STOCK_SEARCH_BAD_QUERY;
    }
    char url[STOCK_SEARCH_URL_MAX];
    snprintf(url, sizeof url, "https://query1.finance.yahoo.com/v8/finance/chart/%s?interval=1d&range=1d", sym);
    stock_search_status_t st = fetch(n, url);
    return st == STOCK_SEARCH_OK ? stock_search_parse_check(n->reply, n->len, sym, out) : st;
}

/* ---- the job on a task ---- */

/* Runs on the worker. Everything it writes is published by the final state change. */
static void worker(void *arg)
{
    stock_search_t *s = arg;
    if (s->check) {
        s->status = stock_search_check(&s->net, s->query, &s->results[0]);
        s->count = s->status == STOCK_SEARCH_OK ? 1 : 0;
    } else {
        s->status = stock_search_find(&s->net, s->query, s->results, STOCK_SEARCH_MAX, &s->count);
    }
    stock_search_state_t expected = STOCK_SEARCH_BUSY;
    if (!atomic_compare_exchange_strong(&s->state, &expected, STOCK_SEARCH_DONE)) {
        atomic_store(&s->state, STOCK_SEARCH_IDLE);   /* abandoned while it ran: nobody wants the result */
    }
}

void stock_search_init(stock_search_t *s, const hal_http_t *http, const hal_runner_t *runner)
{
    memset(s, 0, sizeof *s);
    s->net.http = http;
    s->runner = runner;
    atomic_init(&s->state, STOCK_SEARCH_IDLE);
}

bool stock_search_start(stock_search_t *s, const char *text, bool check)
{
    stock_search_state_t st = atomic_load(&s->state);
    if (st == STOCK_SEARCH_BUSY || st == STOCK_SEARCH_ABANDONED || text == nullptr) {
        return false;
    }
    char trimmed[STOCK_SEARCH_QUERY_MAX + 1];
    while (isspace((unsigned char)*text)) {
        text++;
    }
    snprintf(trimmed, sizeof trimmed, "%s", text);
    for (size_t n = strlen(trimmed); n > 0 && isspace((unsigned char)trimmed[n - 1]); n--) {
        trimmed[n - 1] = '\0';
    }
    if (trimmed[0] == '\0') {
        return false;
    }
    if (check) {
        char sym[STOCK_SYMBOL_MAX];
        if (strlen(trimmed) >= sizeof sym) {
            return false;
        }
        strcpy(sym, trimmed);
        if (!supported(sym)) {
            return false;
        }
        snprintf(trimmed, sizeof trimmed, "%s", sym);
    }
    memcpy(s->query, trimmed, sizeof s->query);
    s->check = check;
    s->count = 0;
    atomic_store(&s->state, STOCK_SEARCH_BUSY);
    if (s->runner == nullptr || s->runner->spawn == nullptr || !s->runner->spawn(s->runner->ctx, "stocksearch", worker, s)) {
        worker(s);   /* no task available: block here rather than not search at all */
    }
    return true;
}

stock_search_state_t stock_search_state(const stock_search_t *s)
{
    return atomic_load(&s->state);
}

bool stock_search_take(stock_search_t *s, stock_match_t *out, size_t max, size_t *count, stock_search_status_t *status,
                       bool *was_check)
{
    if (atomic_load(&s->state) != STOCK_SEARCH_DONE) {
        return false;
    }
    size_t n = s->count < max ? s->count : max;
    memcpy(out, s->results, n * sizeof *out);
    *count = n;
    *status = s->status;
    *was_check = s->check;
    atomic_store(&s->state, STOCK_SEARCH_IDLE);
    return true;
}

void stock_search_discard(stock_search_t *s)
{
    stock_search_state_t expected = STOCK_SEARCH_BUSY;
    if (atomic_compare_exchange_strong(&s->state, &expected, STOCK_SEARCH_ABANDONED)) {
        return;
    }
    expected = STOCK_SEARCH_DONE;
    (void)atomic_compare_exchange_strong(&s->state, &expected, STOCK_SEARCH_IDLE);
}
