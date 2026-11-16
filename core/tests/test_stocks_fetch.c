#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "base/scheduler.h"
#include "stocks/stocks_fetch.h"

/* ---- fake network: replies by URL ---- */

static struct {
    hal_http_result_t result;     /* what every call answers, unless `not_found` matches */
    const char       *not_found;  /* a symbol that answers 404 */
    const char       *body;       /* nullptr = the built-in replies below */
    int               calls;
    char              urls[16][160];
    char              last_url[160];
    bool              had_agent;
} net;

static const char DAY[] =
    "{\"chart\":{\"result\":[{\"meta\":{\"currency\":\"USD\",\"gmtoffset\":-18000,\"regularMarketTime\":1793640000,"
    "\"regularMarketPrice\":150.0,\"previousClose\":100.0,\"longName\":\"Test Inc.\","
    "\"currentTradingPeriod\":{\"pre\":{\"start\":1793610000,\"end\":1793629800,\"gmtoffset\":-18000},"
    "\"regular\":{\"start\":1793629800,\"end\":1793653200,\"gmtoffset\":-18000},"
    "\"post\":{\"start\":1793653200,\"end\":1793667600,\"gmtoffset\":-18000}}},"
    "\"timestamp\":[1793629800],\"indicators\":{\"quote\":[{\"close\":[150.0]}]}}],\"error\":null}}";

/* Eight daily bars ending on 2026-11-02, so 5D is valid. */
static const char YEAR[] =
    "{\"chart\":{\"result\":[{\"meta\":{\"gmtoffset\":-18000},\"timestamp\":[1793025000,1793111400,1793197800,"
    "1793284200,1793370600,1793457000,1793543400,1793629800],\"indicators\":{\"quote\":[{\"close\":"
    "[90.0,92.0,94.0,96.0,98.0,100.0,102.0,104.0]}]}}],\"error\":null}}";

static hal_http_result_t fake_get(void *ctx, const hal_http_req_t *req, hal_http_sink_t sink, void *user)
{
    (void)ctx;
    if (net.calls < 16) {
        snprintf(net.urls[net.calls], sizeof net.urls[0], "%s", req->url);
    }
    snprintf(net.last_url, sizeof net.last_url, "%s", req->url);
    net.calls++;
    net.had_agent = req->headers != nullptr && req->headers[0] != nullptr &&
                    strncmp(req->headers[0], "User-Agent:", 11) == 0;
    if (net.not_found && strstr(req->url, net.not_found)) {
        return (hal_http_result_t){.err = HAL_HTTP_ERR_STATUS, .status = 404};
    }
    if (net.result.err != HAL_HTTP_OK) {
        return net.result;
    }
    const char *body = net.body ? net.body : strstr(req->url, "interval=1d") ? YEAR : DAY;
    if (!sink(user, body, strlen(body))) {
        return (hal_http_result_t){.err = HAL_HTTP_ERR_ABORTED};
    }
    return (hal_http_result_t){.err = HAL_HTTP_OK, .status = 200};
}

static uint32_t fake_now;

static uint32_t clk_now(void *ctx)
{
    (void)ctx;
    return fake_now;
}

static int64_t unix_now = 1793640000;   /* Monday 12:20 New York: regular hours */

static int64_t clk_unix(void *ctx)
{
    (void)ctx;
    return unix_now;
}

static const hal_clock_t clock_ = {.now_ms = clk_now, .unix_s = clk_unix};
static const hal_http_t http_ = {.get = fake_get};

static stocks_fetch_t f;
static store_t store;
static stocks_rec_t body;

static stocks_rec_t published(void)
{
    stocks_rec_t r;
    assert(store_read(&store, STORE_STOCKS, &r, sizeof r, fake_now, nullptr));
    return r;
}

int main(void)
{
    store_init(&store, nullptr);
    assert(store_bind(&store, STORE_STOCKS, &body, sizeof body, STOCKS_MAX_AGE_MS));
    stocks_fetch_init(&f, &http_, &clock_, &store);
    net.result = (hal_http_result_t){.err = HAL_HTTP_OK, .status = 200};

    /* Nothing to do without a list. */
    assert(net_succeeded(stocks_fetch_run(&f)) && net.calls == 0);

    /* The list is published at once: invalid symbols dropped, entries still loading. */
    const char *list[] = {"aapl", "bad symbol", "NVDA", "NOPE"};
    stocks_fetch_set_list(&f, list, 4);
    stocks_rec_t r = published();
    assert(r.count == 3 && strcmp(r.s[0].symbol, "AAPL") == 0 && strcmp(r.s[2].symbol, "NOPE") == 0);
    assert(!r.s[0].have && !r.s[1].have);

    /* One request per run: the symbols in order, with a browser User-Agent. */
    net.not_found = "/NOPE?";
    assert(net_succeeded(stocks_fetch_run(&f)) && net.calls == 1 && strstr(net.urls[0], "/AAPL?interval=5m") && net.had_agent);
    assert(net_succeeded(stocks_fetch_run(&f)) && net_succeeded(stocks_fetch_run(&f)) && net.calls == 3);
    r = published();
    assert(r.s[0].have && r.s[0].price.v == 15000 && r.s[0].session == STOCK_REGULAR && r.s[1].have);
    assert(!r.s[2].have && strcmp(r.s[2].symbol, "NOPE") == 0);   /* a symbol problem is not a network failure */

    /* The year call is on demand: first for the first stock (the default focus), then idle. */
    assert(net_succeeded(stocks_fetch_run(&f)) && strstr(net.urls[3], "/AAPL?interval=1d&range=1y"));
    r = published();
    assert(r.s[0].ret_5d.valid && r.s[0].ret_5d.v == 1064 && r.s[0].ref_pct.v == 200);   /* 104 against 94; 102 against 100 */
    assert(!r.s[1].ret_5d.valid);   /* NVDA has not been asked for */
    assert(net_succeeded(stocks_fetch_run(&f)) && net.calls == 4);
    /* Selecting NVDA asks for its returns, once; the cached AAPL ones stay. */
    stocks_fetch_set_focus(&f, "NVDA");
    assert(net_succeeded(stocks_fetch_run(&f)) && strstr(net.urls[4], "/NVDA?interval=1d&range=1y") && net.calls == 5);
    assert(published().s[1].ret_5d.valid && published().s[0].ret_5d.valid);
    stocks_fetch_set_focus(&f, "AAPL");
    assert(net_succeeded(stocks_fetch_run(&f)) && net.calls == 5);   /* cached: no new call */

    /* While the market trades a stock refreshes every minute, whatever the user's interval; nothing is due
     * before that, and after it the day calls come again. */
    assert(f.refresh_ms == STOCKS_REFRESH_DEFAULT_MS);
    fake_now += STOCKS_TRADING_REFRESH_MS - 1;
    assert(net_succeeded(stocks_fetch_run(&f)) && net.calls == 5);
    fake_now += 1;
    assert(net_succeeded(stocks_fetch_run(&f)) && net.calls == 6 && strstr(net.urls[5], "/AAPL?interval=5m"));
    r = published();
    assert(r.s[0].ret_5d.valid);   /* same trading day: the returns survive a new quote */

    /* A network failure keeps what is on screen and asks for back-off. */
    net.result = (hal_http_result_t){.err = HAL_HTTP_ERR_TIMEOUT};
    assert(!net_succeeded(stocks_fetch_run(&f)) && net.calls == 7);
    r = published();
    assert(r.s[0].have && r.s[1].have);
    net.result = (hal_http_result_t){.err = HAL_HTTP_ERR_STATUS, .status = 429};
    assert(!net_succeeded(stocks_fetch_run(&f)));
    net.result = (hal_http_result_t){.err = HAL_HTTP_OK, .status = 200};

    /* A reply cut off is a failure too, and the stock keeps its data. */
    net.body = "{\"chart\":{\"result\":[{\"meta\":{\"regularMar";
    assert(!net_succeeded(stocks_fetch_run(&f)));
    assert(published().s[0].have && published().s[0].price.v == 15000);
    net.body = nullptr;
    assert(net_succeeded(stocks_fetch_run(&f)));   /* and the next try works */

    /* Reordering the list keeps the data of the symbols that stay. */
    const char *list2[] = {"NVDA", "AAPL", "MSFT"};
    stocks_fetch_set_list(&f, list2, 3);
    r = published();
    assert(r.count == 3 && strcmp(r.s[0].symbol, "NVDA") == 0 && r.s[0].have && r.s[1].have && !r.s[2].have);
    int before = net.calls;
    assert(net_succeeded(stocks_fetch_run(&f)) && net.calls == before + 1 && strstr(net.urls[before], "/MSFT?interval=5m"));

    /* The extended-hours switch makes everything due again, once. */
    for (int i = 0; i < 4; i++) {
        assert(net_succeeded(stocks_fetch_run(&f)));
    }
    before = net.calls;
    assert(net_succeeded(stocks_fetch_run(&f)) && net.calls == before);
    stocks_fetch_set_extended(&f, false);
    stocks_fetch_set_extended(&f, false);
    assert(net_succeeded(stocks_fetch_run(&f)) && net.calls == before + 1);
    stocks_fetch_set_refresh(&f, 60'000);
    assert(f.refresh_ms == 60'000);

    /* A closed market (Saturday) holds still: the next session is far off, so it waits the longest the data
     * may sit, not the user's 5 minutes. */
    unix_now += 5 * 86400;
    stocks_fetch_set_refresh(&f, 300'000);
    stocks_fetch_set_list(&f, list, 1);
    for (int k = 0; k < 3; k++) {
        assert(net_succeeded(stocks_fetch_run(&f)));
    }
    assert(published().s[0].session == STOCK_CLOSED && published().s[0].gmtoff == -18000);
    before = net.calls;
    fake_now += 300'000;
    assert(net_succeeded(stocks_fetch_run(&f)) && net.calls == before);
    fake_now += STOCKS_CLOSED_MAX_MS - 300'000 - 1;
    assert(net_succeeded(stocks_fetch_run(&f)) && net.calls == before);
    fake_now += 1;
    assert(net_succeeded(stocks_fetch_run(&f)) && net.calls == before + 1);
    assert(STOCKS_CLOSED_MAX_MS < STOCKS_MAX_AGE_MS);

    /* Sunday 19:50 in New York, ten minutes before overnight trading starts: the next call lands at the
     * open, not later. Without the extended switch the next session is Monday's, so it waits the cap. */
    unix_now += 31 * 3600 + 30 * 60;
    stocks_fetch_set_extended(&f, true);   /* an earlier step left it off */
    stocks_fetch_set_refresh(&f, 60'000);
    before = net.calls;
    assert(net_succeeded(stocks_fetch_run(&f)) && net.calls == before + 1 && strstr(net.last_url, "includePrePost=true"));
    fake_now += 10 * 60'000 - 1;
    assert(net_succeeded(stocks_fetch_run(&f)) && net.calls == before + 1);
    fake_now += 1;
    assert(net_succeeded(stocks_fetch_run(&f)) && net.calls == before + 2);
    stocks_fetch_set_extended(&f, false);
    assert(net_succeeded(stocks_fetch_run(&f)) && net.calls == before + 3 && strstr(net.last_url, "includePrePost") == nullptr);
    fake_now += 10 * 60'000;
    assert(net_succeeded(stocks_fetch_run(&f)) && net.calls == before + 3);
    fake_now += STOCKS_CLOSED_MAX_MS - 10 * 60'000;
    assert(net_succeeded(stocks_fetch_run(&f)) && net.calls == before + 4);
    stocks_fetch_set_extended(&f, true);

    /* A list can be emptied. */
    stocks_fetch_set_list(&f, nullptr, 0);
    assert(published().count == 0);
    assert(net_succeeded(stocks_fetch_run(&f)));

    /* A new list is filled with the focused stock first, then in list order. */
    const char *list3[] = {"TSLA", "AMD", "META"};
    stocks_fetch_set_list(&f, list3, 3);
    stocks_fetch_set_focus(&f, "META");
    assert(net_succeeded(stocks_fetch_run(&f)) && strstr(net.last_url, "/META?"));
    assert(net_succeeded(stocks_fetch_run(&f)) && strstr(net.last_url, "/TSLA?"));
    assert(net_succeeded(stocks_fetch_run(&f)) && strstr(net.last_url, "/AMD?"));
    stocks_fetch_set_focus(&f, "");
    stocks_fetch_set_list(&f, nullptr, 0);

    /* Under the scheduler the job reports failures so the back-off applies. */
    sched_t sched;
    sched_init(&sched, nullptr);
    stocks_fetch_set_list(&f, list2, 3);
    int id = sched_add(&sched, &(sched_spec_t){.name = "stocks", .run_net = stocks_fetch_run, .user = &f,
                                               .period_ms = STOCKS_RUN_PERIOD_MS}, fake_now);
    assert(id >= 0);
    net.result = (hal_http_result_t){.err = HAL_HTTP_ERR_TIMEOUT};
    f.slot[0].day_done = false;
    sched_step(&sched, fake_now);
    assert(sched_failures(&sched, id) == 1);
    net_result_t last;
    assert(sched_last(&sched, id, &last) && last.status == NET_TIMEOUT);

    /* No connection is its own status and does not climb the back-off. */
    net.result = (hal_http_result_t){.err = HAL_HTTP_ERR_NETWORK};
    fake_now += 120'000;
    f.slot[0].day_done = false;
    sched_step(&sched, fake_now);
    assert(sched_failures(&sched, id) == 1);
    assert(sched_last(&sched, id, &last) && last.status == NET_NO_CONNECTION);

    printf("test_stocks_fetch: ok\n");
    return 0;
}
