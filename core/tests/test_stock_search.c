#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "stocks/stock_search.h"

static struct {
    hal_http_result_t result;
    const char       *body;
    int               calls;
    char              url[STOCK_SEARCH_URL_MAX + 64];
    bool              had_agent;
} net;

static hal_http_result_t fake_get(void *ctx, const hal_http_req_t *req, hal_http_sink_t sink, void *user)
{
    (void)ctx;
    net.calls++;
    snprintf(net.url, sizeof net.url, "%s", req->url);
    net.had_agent = req->headers != nullptr && req->headers[0] != nullptr &&
                    strncmp(req->headers[0], "User-Agent:", 11) == 0;
    if (net.result.err == HAL_HTTP_OK && !sink(user, net.body, strlen(net.body))) {
        return (hal_http_result_t){.err = HAL_HTTP_ERR_ABORTED};
    }
    return net.result;
}

static struct {
    hal_task_fn_t entry;
    void         *arg;
} task;

static bool fake_spawn(void *ctx, const char *name, hal_task_fn_t entry, void *arg)
{
    (void)ctx;
    (void)name;
    task.entry = entry;
    task.arg = arg;
    return true;
}

static void run_task(void)
{
    hal_task_fn_t e = task.entry;
    task.entry = nullptr;
    e(task.arg);
}

/* Yahoo's reply for "nv", trimmed: a stock, a foreign listing, a future, an ETF, a duplicate, a Toronto stock. */
static const char FIND[] =
    "{\"count\":8,\"quotes\":["
    "{\"exchange\":\"NMS\",\"shortname\":\"NVIDIA Corporation\",\"quoteType\":\"EQUITY\",\"symbol\":\"NVDA\",\"longname\":\"NVIDIA Corporation\"},"
    "{\"exchange\":\"LSE\",\"shortname\":\"Vodafone\",\"quoteType\":\"EQUITY\",\"symbol\":\"VOD.L\"},"
    "{\"exchange\":\"CME\",\"shortname\":\"NVIDIA future\",\"quoteType\":\"FUTURE\",\"symbol\":\"SNVDA=F\"},"
    "{\"exchange\":\"NGM\",\"quoteType\":\"ETF\",\"symbol\":\"NVDL\",\"longname\":\"GraniteShares 2x Long NVDA Daily ETF\"},"
    "{\"exchange\":\"NMS\",\"shortname\":\"again\",\"quoteType\":\"EQUITY\",\"symbol\":\"NVDA\"},"
    "{\"exchange\":\"TOR\",\"shortname\":\"Nvidia CDR\",\"quoteType\":\"EQUITY\",\"symbol\":\"NVDA.TO\"},"
    "{\"exchange\":\"NYQ\",\"shortname\":\"Novo Nordisk A/S\",\"quoteType\":\"EQUITY\",\"symbol\":\"NVO\"},"
    "{\"exchange\":\"NYQ\",\"shortname\":\"NVR Inc\",\"quoteType\":\"EQUITY\",\"symbol\":\"NVR\"}],\"news\":[]}";

static const char CHART[] =
    "{\"chart\":{\"result\":[{\"meta\":{\"currency\":\"USD\",\"symbol\":\"BRK-B\",\"longName\":\"Berkshire Hathaway Inc.\","
    "\"regularMarketPrice\":512.3}}],\"error\":null}}";

int main(void)
{
    char url[STOCK_SEARCH_URL_MAX];
    stock_match_t m[STOCK_SEARCH_MAX];
    size_t n;

    /* the URL: trimmed, encoded, cut, and nothing for empty text */
    assert(stock_search_url(url, sizeof url, "  nv da ") > 0 && strstr(url, "&q=nv%20da") && url[strlen(url) - 1] == 'a');
    assert(stock_search_url(url, sizeof url, "BRK.B") > 0 && strstr(url, "&q=BRK.B"));
    assert(stock_search_url(url, sizeof url, "") == 0 && stock_search_url(url, sizeof url, "   ") == 0);
    assert(stock_search_url(url, sizeof url, nullptr) == 0 && stock_search_url(url, 20, "nv") == 0);
    char longq[100];
    memset(longq, '&', sizeof longq - 1);
    longq[sizeof longq - 1] = '\0';
    assert(stock_search_url(url, sizeof url, longq) > 0 && strlen(url) < sizeof url);   /* cut, every byte encoded, still fits */

    /* parse: stocks and ETFs on supported markets, in order, no duplicates, at most four */
    assert(stock_search_parse(FIND, strlen(FIND), m, STOCK_SEARCH_MAX, &n) == STOCK_SEARCH_OK && n == 4);
    assert(!strcmp(m[0].symbol, "NVDA") && !strcmp(m[0].name, "NVIDIA Corporation"));
    assert(!strcmp(m[1].symbol, "NVDL") && !strcmp(m[1].name, "GraniteShares 2x Long NVDA Daily ETF"));   /* longname when no shortname */
    assert(!strcmp(m[2].symbol, "NVDA.TO") && !strcmp(m[3].symbol, "NVO"));
    assert(stock_search_parse(FIND, strlen(FIND), m, 2, &n) == STOCK_SEARCH_OK && n == 2);
    assert(stock_search_parse("{\"quotes\":[]}", 13, m, 4, &n) == STOCK_SEARCH_NO_MATCH && n == 0);
    assert(stock_search_parse("{\"count\":0}", 11, m, 4, &n) == STOCK_SEARCH_NO_MATCH);
    assert(stock_search_parse("{\"finance\":{\"error\":{}}}", 24, m, 4, &n) == STOCK_SEARCH_BAD_REPLY);
    assert(stock_search_parse("nope", 4, m, 4, &n) == STOCK_SEARCH_BAD_REPLY);
    static const char FOREIGN[] = "{\"quotes\":[{\"quoteType\":\"EQUITY\",\"symbol\":\"7203.T\"},{\"quoteType\":\"INDEX\",\"symbol\":\"^GSPC\"}]}";
    assert(stock_search_parse(FOREIGN, strlen(FOREIGN), m, 4, &n) == STOCK_SEARCH_NO_MATCH);

    /* check: a priced symbol gives its name; an error reply or no price is NO_MATCH */
    stock_match_t one;
    assert(stock_search_parse_check(CHART, strlen(CHART), "BRK-B", &one) == STOCK_SEARCH_OK);
    assert(!strcmp(one.symbol, "BRK-B") && !strcmp(one.name, "Berkshire Hathaway Inc."));
    static const char GONE[] = "{\"chart\":{\"result\":null,\"error\":{\"code\":\"Not Found\"}}}";
    assert(stock_search_parse_check(GONE, strlen(GONE), "ZZZZ", &one) == STOCK_SEARCH_NO_MATCH);
    static const char NOPRICE[] = "{\"chart\":{\"result\":[{\"meta\":{\"symbol\":\"X\"}}]}}";
    assert(stock_search_parse_check(NOPRICE, strlen(NOPRICE), "X", &one) == STOCK_SEARCH_NO_MATCH);
    assert(stock_search_parse_check("[]", 2, "X", &one) == STOCK_SEARCH_BAD_REPLY);

    /* blocking calls */
    const hal_http_t http = {.get = fake_get};
    static stock_search_net_t sn;
    sn.http = &http;
    net.result = (hal_http_result_t){.err = HAL_HTTP_OK, .status = 200};
    net.body = FIND;
    assert(stock_search_find(&sn, "nv", m, 4, &n) == STOCK_SEARCH_OK && n == 4 && net.calls == 1);
    assert(strstr(net.url, "/v1/finance/search?") && strstr(net.url, "&q=nv") && net.had_agent);
    assert(stock_search_find(&sn, "  ", m, 4, &n) == STOCK_SEARCH_BAD_QUERY && net.calls == 1);
    net.result = (hal_http_result_t){.err = HAL_HTTP_ERR_TIMEOUT};
    assert(stock_search_find(&sn, "nv", m, 4, &n) == STOCK_SEARCH_NETWORK && n == 0);
    net.result = (hal_http_result_t){.err = HAL_HTTP_ERR_STATUS, .status = 429};
    assert(stock_search_find(&sn, "nv", m, 4, &n) == STOCK_SEARCH_NETWORK);

    net.result = (hal_http_result_t){.err = HAL_HTTP_OK, .status = 200};
    net.body = CHART;
    net.calls = 0;
    assert(stock_search_check(&sn, "brk-b", &one) == STOCK_SEARCH_OK && net.calls == 1);
    assert(strstr(net.url, "/v8/finance/chart/BRK-B?") && net.had_agent && !strcmp(one.symbol, "BRK-B"));
    assert(stock_search_check(&sn, "NOT A SYMBOL", &one) == STOCK_SEARCH_BAD_QUERY && net.calls == 1);
    assert(stock_search_check(&sn, "VOD.L", &one) == STOCK_SEARCH_BAD_QUERY && net.calls == 1);
    net.result = (hal_http_result_t){.err = HAL_HTTP_ERR_STATUS, .status = 404};
    assert(stock_search_check(&sn, "ZZZZ", &one) == STOCK_SEARCH_NO_MATCH);

    /* a reply bigger than the buffer is a bad reply, not a crash */
    static char big[STOCK_SEARCH_REPLY_MAX + 100];
    memset(big, ' ', sizeof big - 1);
    net.result = (hal_http_result_t){.err = HAL_HTTP_OK, .status = 200};
    net.body = big;
    assert(stock_search_find(&sn, "nv", m, 4, &n) == STOCK_SEARCH_BAD_REPLY);

    /* on a task: busy until it has run, then done once */
    const hal_runner_t runner = {.spawn = fake_spawn};
    static stock_search_t s;
    stock_search_init(&s, &http, &runner);
    bool was_check;
    stock_search_status_t st;
    net.body = FIND;
    net.calls = 0;
    assert(stock_search_state(&s) == STOCK_SEARCH_IDLE && !stock_search_take(&s, m, 4, &n, &st, &was_check));
    assert(!stock_search_start(&s, "  ", false) && !stock_search_start(&s, nullptr, false));
    assert(!stock_search_start(&s, "two words", true) && net.calls == 0);   /* a check wants a symbol */
    assert(stock_search_start(&s, "nv", false) && stock_search_state(&s) == STOCK_SEARCH_BUSY && net.calls == 0);
    assert(!stock_search_start(&s, "nvd", false));   /* one at a time */
    run_task();
    assert(stock_search_state(&s) == STOCK_SEARCH_DONE);
    assert(stock_search_take(&s, m, 4, &n, &st, &was_check) && st == STOCK_SEARCH_OK && n == 4 && !was_check);
    assert(stock_search_state(&s) == STOCK_SEARCH_IDLE && !stock_search_take(&s, m, 4, &n, &st, &was_check));

    /* a check on a task */
    net.body = CHART;
    assert(stock_search_start(&s, " brk-b ", true));
    run_task();
    assert(stock_search_take(&s, m, 4, &n, &st, &was_check) && st == STOCK_SEARCH_OK && n == 1 && was_check);
    assert(!strcmp(m[0].symbol, "BRK-B") && strstr(net.url, "/chart/BRK-B?"));

    /* leaving while it runs: the result is dropped and a new job waits for the worker to end */
    net.body = FIND;
    assert(stock_search_start(&s, "nv", false));
    stock_search_discard(&s);
    assert(stock_search_state(&s) == STOCK_SEARCH_ABANDONED && !stock_search_start(&s, "nv", false));
    run_task();
    assert(stock_search_state(&s) == STOCK_SEARCH_IDLE && !stock_search_take(&s, m, 4, &n, &st, &was_check));

    /* a finished result that is discarded is gone */
    assert(stock_search_start(&s, "nv", false));
    run_task();
    stock_search_discard(&s);
    assert(!stock_search_take(&s, m, 4, &n, &st, &was_check));

    /* without a runner the job runs inside start */
    static stock_search_t direct;
    stock_search_init(&direct, &http, nullptr);
    assert(stock_search_start(&direct, "nv", false) && stock_search_state(&direct) == STOCK_SEARCH_DONE);
    assert(stock_search_take(&direct, m, 4, &n, &st, &was_check) && n == 4);

    puts("ok");
    return 0;
}
