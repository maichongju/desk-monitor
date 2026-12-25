#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "base/scheduler.h"
#include "stocks/stocks_fetch.h"

/* ---- fake network: replies by URL ---- */

static struct {
    hal_http_result_t result;     /* what every call answers, unless `not_found` matches */
    const char       *not_found;  /* a symbol that answers 404 */
    const char       *failing;    /* calls whose URL holds this answer `failure` */
    hal_http_result_t failure;
    const char       *body;       /* nullptr = the built-in replies below */
    int               calls;
    char              urls[16][160];
    char              last_url[160];
    bool              had_agent;
    const char       *select_during_call;   /* the UI selects this stock while the request is out */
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

static stocks_fetch_t f;

static hal_http_result_t fake_get(void *ctx, const hal_http_req_t *req, hal_http_sink_t sink, void *user)
{
    (void)ctx;
    if (net.calls < 16) {
        snprintf(net.urls[net.calls], sizeof net.urls[0], "%s", req->url);
    }
    snprintf(net.last_url, sizeof net.last_url, "%s", req->url);
    net.calls++;
    if (net.select_during_call) {
        stocks_fetch_set_focus(&f, net.select_during_call);
        net.select_during_call = nullptr;
    }
    net.had_agent = req->headers != nullptr && req->headers[0] != nullptr &&
                    strncmp(req->headers[0], "User-Agent:", 11) == 0;
    if (net.not_found && strstr(req->url, net.not_found)) {
        return (hal_http_result_t){.err = HAL_HTTP_ERR_STATUS, .status = 404};
    }
    if (net.failing && strstr(req->url, net.failing)) {
        return net.failure;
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

static store_t store;
static stocks_rec_t body;

static stocks_rec_t published(void)
{
    stocks_rec_t r;
    assert(store_read(&store, STORE_STOCKS, &r, sizeof r, fake_now, nullptr));
    return r;
}

static void fresh_list(const char *const *symbols, size_t count)
{
    memset(&net, 0, sizeof net);
    net.result = (hal_http_result_t){.err = HAL_HTTP_OK, .status = 200};
    unix_now = 1793640000;
    store_init(&store, nullptr);
    assert(store_bind(&store, STORE_STOCKS, &body, sizeof body, STOCKS_MAX_AGE_MS));
    stocks_fetch_init(&f, &http_, &clock_, &store);
    stocks_fetch_set_list(&f, symbols, count);
}

static char day_reply[1024];

/* The next replies say that the last trade was at `traded`. */
static void traded_at(long long traded)
{
    int n = snprintf(day_reply, sizeof day_reply, "%s", DAY);
    char *at = strstr(day_reply, "1793640000");
    assert(n < (int)sizeof day_reply && at != nullptr);
    char digits[11];
    snprintf(digits, sizeof digits, "%lld", traded);
    memcpy(at, digits, 10);
    net.body = day_reply;
}

/* A market that should be open but where nothing is traded has closed. */
static void test_a_quiet_market_is_closed(void)
{
    const char *list[] = {"AAPL", "THIN", "RY.TO"};
    fresh_list(list, 3);
    stocks_fetch_set_extended(&f, false);
    const long long noon = 1793640000;
    traded_at(noon - 10);
    assert(net_succeeded(stocks_fetch_run(&f)) && published().s[0].session == STOCK_REGULAR);
    net.body = nullptr;
    assert(net_succeeded(stocks_fetch_run(&f)));   /* the year of the first */

    /* A stock that is traded rarely is not enough while another one there is traded; the other market does not count. */
    traded_at(noon - 3600);
    assert(net_succeeded(stocks_fetch_run(&f)) && published().s[1].session == STOCK_REGULAR);
    assert(net_succeeded(stocks_fetch_run(&f)) && published().s[2].session == STOCK_CLOSED);

    /* Half an hour without a trade anywhere; then trading goes on. */
    traded_at(noon);
    unix_now += STOCKS_QUIET_S;
    fake_now += STOCKS_CLOSED_MAX_MS;
    for (int i = 0; i < 3; i++) {
        assert(net_succeeded(stocks_fetch_run(&f)));
    }
    assert(published().s[0].session == STOCK_REGULAR && published().s[2].session == STOCK_REGULAR);   /* exactly half an hour */
    unix_now++;
    fake_now += STOCKS_CLOSED_MAX_MS;
    for (int i = 0; i < 3; i++) {
        assert(net_succeeded(stocks_fetch_run(&f)));
    }
    for (int i = 0; i < 3; i++) {
        assert(published().s[i].session == STOCK_CLOSED && published().s[i].price.valid);
    }
    traded_at((long long)unix_now - 60);
    fake_now += STOCKS_CLOSED_MAX_MS;
    assert(net_succeeded(stocks_fetch_run(&f)) && published().s[0].session == STOCK_REGULAR);

    /* Just after the opening the last trade is of the day before. */
    fresh_list(list, 1);
    unix_now = 1793629800 + 60;
    traded_at(1793629800 - 60'000);
    assert(net_succeeded(stocks_fetch_run(&f)) && published().s[0].session == STOCK_REGULAR);
}

/* One symbol whose calls keep failing must not take every run. */
static void test_one_bad_symbol_does_not_block_the_rest(void)
{
    const char *list[] = {"BADSYM", "AAPL", "NVDA"};
    const hal_http_result_t about_symbol[] = {
        {.err = HAL_HTTP_ERR_STATUS, .status = 500},
        {.err = HAL_HTTP_ERR_TIMEOUT},
        {.err = HAL_HTTP_ERR_ABORTED},   /* the reply was too big */
        {.err = HAL_HTTP_ERR_OTHER},
    };
    for (size_t k = 0; k < sizeof about_symbol / sizeof about_symbol[0]; k++) {
        fresh_list(list, 3);
        net.failing = "/BADSYM?";
        net.failure = about_symbol[k];
        assert(!net_succeeded(stocks_fetch_run(&f)));   /* the scheduler still backs off */
        assert(net_succeeded(stocks_fetch_run(&f)) && strstr(net.last_url, "/AAPL?"));
        assert(net_succeeded(stocks_fetch_run(&f)) && strstr(net.last_url, "/NVDA?"));
        assert(published().s[1].have && published().s[2].have);
        /* and it is tried again later, not dropped */
        fake_now += STOCKS_TRADING_REFRESH_MS;
        int before = net.calls;
        for (int i = 0; i < 4; i++) {
            (void)stocks_fetch_run(&f);
        }
        bool again = false;
        for (int i = before; i < net.calls; i++) {
            again = again || strstr(net.urls[i], "/BADSYM?") != nullptr;
        }
        assert(again);
    }

    /* a cut-off reply is the same */
    fresh_list(list, 3);
    net.body = "{\"chart\":{\"result\":[{\"meta\":{\"regularMar";
    assert(stocks_fetch_run(&f).status == NET_BAD_REPLY);
    net.body = nullptr;
    assert(net_succeeded(stocks_fetch_run(&f)) && strstr(net.last_url, "/AAPL?"));

    /* what is the service's or the device's trouble is not the symbol's: the same one is asked again */
    const hal_http_result_t not_the_symbol[] = {
        {.err = HAL_HTTP_ERR_NETWORK},
        {.err = HAL_HTTP_ERR_STATUS, .status = 429},
        {.err = HAL_HTTP_ERR_CANCELLED},
    };
    for (size_t k = 0; k < sizeof not_the_symbol / sizeof not_the_symbol[0]; k++) {
        fresh_list(list, 3);
        net.failing = "/BADSYM?";
        net.failure = not_the_symbol[k];
        assert(!net_succeeded(stocks_fetch_run(&f)));
        assert(!net_succeeded(stocks_fetch_run(&f)) && strstr(net.last_url, "/BADSYM?"));
    }

    /* the year call waits too, and the data on screen stays */
    const char *one[] = {"AAPL"};
    fresh_list(one, 1);
    assert(net_succeeded(stocks_fetch_run(&f)));
    net.failing = "interval=1d";
    net.failure = (hal_http_result_t){.err = HAL_HTTP_ERR_STATUS, .status = 500};
    assert(!net_succeeded(stocks_fetch_run(&f)));
    int before = net.calls;
    assert(net_succeeded(stocks_fetch_run(&f)) && net.calls == before);
    assert(published().s[0].have);
    net.failing = nullptr;
    fake_now += STOCKS_TRADING_REFRESH_MS;
    assert(net_succeeded(stocks_fetch_run(&f)) && net_succeeded(stocks_fetch_run(&f)));
    assert(published().s[0].ret_5d.valid);
}

/* The record carries the selected stock's closes, from the year calls already made. */
static void test_history_follows_the_selection(void)
{
    const char *list[] = {"AAPL", "NVDA"};
    fresh_list(list, 2);
    assert(published().history.count == 0);
    for (int i = 0; i < 3; i++) {   /* two day calls, then the year of the first */
        assert(net_succeeded(stocks_fetch_run(&f)));
    }
    stocks_rec_t r = published();
    assert(strcmp(r.history.symbol, "AAPL") == 0 && r.history.count == 8 && r.history.close[7] == 10400);

    /* Selecting another stock drops the first one's closes at once, without making the data look newer. */
    fake_now += 5'000;
    store_info_t before, after;
    assert(store_info(&store, STORE_STOCKS, fake_now, &before));
    stocks_fetch_set_focus(&f, "NVDA");
    assert(store_info(&store, STORE_STOCKS, fake_now, &after));
    assert(after.version != before.version && after.age_ms == before.age_ms);
    assert(published().history.count == 0);
    assert(net_succeeded(stocks_fetch_run(&f)) && strstr(net.last_url, "/NVDA?interval=1d"));
    assert(strcmp(published().history.symbol, "NVDA") == 0 && published().history.count == 8);

    int calls = net.calls;
    stocks_fetch_set_focus(&f, "AAPL");
    assert(strcmp(published().history.symbol, "AAPL") == 0);
    assert(net_succeeded(stocks_fetch_run(&f)) && net.calls == calls);   /* no additional request */

    /* The selection changes while a year reply is on its way: it goes to the stock it was asked for. */
    fresh_list(list, 2);
    for (int i = 0; i < 2; i++) {
        assert(net_succeeded(stocks_fetch_run(&f)));
    }
    net.select_during_call = "NVDA";
    assert(net_succeeded(stocks_fetch_run(&f)) && strstr(net.last_url, "/AAPL?interval=1d"));
    assert(published().history.count == 0 && published().s[0].ret_5d.valid);
    stocks_fetch_set_focus(&f, "AAPL");
    assert(published().history.count == 8);

    /* A stock that leaves the list takes its closes with it, and the prices that stay keep their age. */
    const char *rest[] = {"NVDA"};
    fake_now += 5'000;
    assert(store_info(&store, STORE_STOCKS, fake_now, &before));
    stocks_fetch_set_list(&f, rest, 1);
    assert(store_info(&store, STORE_STOCKS, fake_now, &after));
    assert(after.version != before.version && after.age_ms == before.age_ms && after.age_ms >= 5'000);
    stocks_fetch_set_list(&f, list, 2);
    assert(published().history.count == 0);
}

/* Holding a symbol back must not leave idle runs that pass for success: in an outage the back-off keeps growing. */
static void test_outage_still_backs_off(void)
{
    const char *list[] = {"AAPL", "NVDA", "MSFT"};
    for (size_t count = 1; count <= 3; count++) {
        fresh_list(list, count);
        net.result = (hal_http_result_t){.err = HAL_HTTP_ERR_STATUS, .status = 500};
        sched_t s;
        sched_init(&s, nullptr);
        int id = sched_add(&s, &(sched_spec_t){.name = "stocks", .run_net = stocks_fetch_run, .user = &f,
                                               .period_ms = STOCKS_RUN_PERIOD_MS}, fake_now);
        for (int sec = 0; sec < 3600; sec++) {
            fake_now += 1'000;
            sched_step(&s, fake_now);
        }
        assert(sched_failures(&s, id) >= 6 && net.calls <= 12);
    }
}

/* A refresh by hand: every day call and the chart of the focused stock are due again, and it is known when they are in. */
static void test_force(void)
{
    const char *list[] = {"AAPL", "NVDA"};
    fresh_list(list, 2);
    for (int i = 0; i < 3; i++) {
        assert(net_succeeded(stocks_fetch_run(&f)));
    }
    assert(!stocks_fetch_pending(&f) && net.calls == 3);
    stocks_fetch_force(&f);
    assert(stocks_fetch_pending(&f));
    assert(net_succeeded(stocks_fetch_run(&f)) && strstr(net.urls[3], "/AAPL?interval=5m") && stocks_fetch_pending(&f));
    assert(net_succeeded(stocks_fetch_run(&f)) && strstr(net.urls[4], "/NVDA?interval=5m") && stocks_fetch_pending(&f));
    assert(net_succeeded(stocks_fetch_run(&f)) && strstr(net.urls[5], "/AAPL?interval=1d&range=1y"));
    assert(!stocks_fetch_pending(&f));
    assert(net_succeeded(stocks_fetch_run(&f)) && net.calls == 6);
}

int main(void)
{
    test_history_follows_the_selection();
    test_outage_still_backs_off();
    test_force();
    test_a_quiet_market_is_closed();
    test_one_bad_symbol_does_not_block_the_rest();
    memset(&net, 0, sizeof net);
    fake_now = 0;
    unix_now = 1793640000;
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

    /* One request per run: the symbols in order, with a User-Agent. */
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
    net.not_found = nullptr;   /* the failed symbol waits, so the next run may ask for any of the others */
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
