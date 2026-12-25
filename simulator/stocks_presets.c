#include "stocks_presets.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "stocks/market_days.h"

typedef struct {
    const char *symbol, *name;
    int32_t     prev;       /* previous close, cents */
    int32_t     day_pct;    /* today's regular-session change, hundredths of a percent */
    int32_t     ext_pct;    /* the extended-hours move from today's close, hundredths of a percent */
    int32_t     ret[3];     /* 5D, 3M, YTD */
} demo_t;

static const demo_t DEMO[] = {
    {"AAPL",  "Apple",         22756,   80,   14, {120, 640, 1820}},
    {"NVDA",  "Nvidia",        14292, -120,  -29, {-210, 10820, 14630}},
    {"MSFT",  "Microsoft",     41720,   30,    4, {80, 410, 1260}},
    {"GOOG", "Alphabet",      17220,   50,   -6, {-40, 530, 2210}},
    {"TSLA",  "Tesla",         25380, -210,  -49, {-380, -1250, 840}},
    {"AMZN",  "Amazon",        19620,  110,   20, {150, 780, 1490}},
    {"BRK.A", "Berkshire",  71245000,  -10,    2, {20, 210, 940}},
    {"RY.TO", "Royal Bank",    28310,   80,    0, {60, 330, 1180}},
    {"SHOP.TO", "Shopify",     15096,   89,    0, {310, 1240, 2760}},
    {"GOOGL", "Alphabet",      17120,   50,   -6, {-40, 530, 2210}},
};
constexpr int DEMO_COUNT = sizeof DEMO / sizeof DEMO[0];

/* Presets after the five market states: the market is open in all of them. */
enum { PRESET_LONG = 5, PRESET_MISSING, PRESET_NEW, PRESET_SHORT };

static const char *const NAMES[STOCKS_PRESET_COUNT] = {"open", "pre-market", "after hours", "overnight", "closed",
                                                         "long numbers", "missing values", "new on the market", "short day"};

const char *stocks_preset_name(int index)
{
    return index >= 0 && index < STOCKS_PRESET_COUNT ? NAMES[index] : "?";
}

static int32_t pct_of(int32_t base, int32_t hundredths)
{
    return (int32_t)llround((double)base * (1.0 + hundredths / 10000.0));
}

static int32_t larger(int32_t a, int32_t b)
{
    return a > b ? a : b;
}

/* A believable walk from `from` to `to` over the slots [a, b): a slow drift with a few wiggles. */
static void walk(stock_t *s, int a, int b, int32_t from, int32_t to, int seed)
{
    for (int i = a; i < b; i++) {
        double f = b - a > 1 ? (double)(i - a) / (b - a - 1) : 1.0;
        double wiggle = sin(i * 0.37 + seed) * 0.0035 + sin(i * 1.3 + seed * 2) * 0.0012;
        double v = from + (to - from) * f + (double)from * wiggle * sin(f * 3.14159);
        s->series[i] = (int32_t)llround(v);
    }
}

/* Weekdays ending 2026-12-22 for one stock, ending at its price: a year, or the `days` since it is on the market. */
static void history(stocks_rec_t *rec, const stock_t *s, int days)
{
    stock_history_t *h = &rec->history;
    memcpy(h->symbol, s->symbol, sizeof h->symbol);
    constexpr int LAST = 20'809;   /* days since 1970 */
    int32_t end = s->price.v;
    for (int day = LAST - days; day <= LAST && h->count < STOCK_HISTORY_MAX; day++) {
        int weekday = (day + 4) % 7;
        if (weekday == 0 || weekday == 6) {
            continue;
        }
        double f = (day - (LAST - 364)) / 364.0;
        double wiggle = sin(f * 19) * 0.05 + sin(f * 71) * 0.015;
        h->day[h->count] = (uint16_t)day;
        h->close[h->count++] = (int32_t)llround(end * (0.82 + 0.18 * f + wiggle * (1.0 - f)));
    }
}

static demo_t demo_of(const char *symbol, int preset)
{
    demo_t d = {.symbol = symbol, .name = "Example Company", .prev = 8000 + symbol[0] * 100, .day_pct = 60, .ext_pct = 10};
    for (int i = 0; i < DEMO_COUNT; i++) {
        d = strcmp(DEMO[i].symbol, symbol) == 0 ? DEMO[i] : d;
    }
    if (preset == PRESET_LONG && strcmp(symbol, "BRK.A") == 0) {
        d.prev = 69430000;
        d.day_pct = 261;
        d.name = "Berkshire Hathaway Incorporated, Class A Common Stock";
    } else if (preset == PRESET_LONG && strcmp(symbol, "SHOP.TO") == 0) {
        d.prev = 68372;
        d.day_pct = 10820;
    }
    return d;
}

/* What can be absent from an answer: nothing at all for the second stock, all but the price for the third and most of the
 * chosen one, which also has no year of closes yet. */
static void remove_values(stocks_rec_t *rec, stock_t *chosen)
{
    opt_i32_t none = {};
    chosen->ref_price = chosen->ref_pct = chosen->day_low = chosen->day_high = chosen->wk_low = chosen->chg = none;
    if (rec->count > 1 && chosen != &rec->s[1]) {
        rec->s[1].have = false;
    }
    if (rec->count > 2) {
        stock_t *s = &rec->s[2];
        s->pct = s->chg = s->base = s->ref_price = s->ref_pct = s->day_low = s->day_high = s->wk_low = s->wk_high = none;
        memset(s->series, 0, sizeof s->series);
    }
    rec->history = (stock_history_t){};
}

bool stocks_preset_fill(int index, const char *const *symbols, int count, const char *chosen, stocks_rec_t *rec)
{
    if (index < 0 || index >= STOCKS_PRESET_COUNT) {
        return false;
    }
    memset(rec, 0, sizeof *rec);
    rec->count = (uint8_t)count;
    static const stock_session_t SESSION[STOCKS_PRESET_COUNT] = {STOCK_REGULAR, STOCK_PRE, STOCK_AFTER,
                                                                  STOCK_OVERNIGHT, STOCK_CLOSED, STOCK_REGULAR, STOCK_REGULAR,
                                                                  STOCK_REGULAR, STOCK_REGULAR};
    for (int i = 0; i < count; i++) {
        const demo_t demo = demo_of(symbols[i], index), *d = &demo;
        stock_t *s = &rec->s[i];
        bool toronto = stocks_market(d->symbol) == MARKET_TORONTO;
        stock_session_t ses = SESSION[index];
        if (toronto && (ses == STOCK_PRE || ses == STOCK_AFTER || ses == STOCK_OVERNIGHT)) {
            ses = STOCK_CLOSED;   /* Toronto has no extended hours */
        }
        snprintf(s->symbol, sizeof s->symbol, "%s", d->symbol);
        snprintf(s->name, sizeof s->name, "%s", d->name);
        snprintf(s->currency, sizeof s->currency, "%s", toronto ? "CAD" : "USD");
        s->have = true;
        s->session = ses;
        s->hours = market_hours_until(stocks_market(d->symbol), index == PRESET_SHORT ? MARKET_CLOSES_EARLY : MARKET_CLOSES);
        int32_t close = pct_of(d->prev, d->day_pct);
        int32_t prev_pct = (i * 37) % 180 - 60;   /* yesterday's own change, for the close block */

        /* 4:00 is slot 48, 9:30 slot 114, 16:00 slot 192, 20:00 slot 240 */
        int reg_from = 114, reg_to = 192;
        if (ses == STOCK_REGULAR) {
            s->price = (opt_i32_t){true, close};
            s->base = (opt_i32_t){true, d->prev};
            walk(s, 48, 114, d->prev, pct_of(d->prev, -20), i);
            walk(s, 114, index == PRESET_SHORT ? 144 : 156, pct_of(d->prev, -20), close, i);
        } else if (ses == STOCK_PRE) {
            int32_t live = pct_of(d->prev, d->ext_pct * 3);
            s->price = (opt_i32_t){true, live};
            s->base = (opt_i32_t){true, d->prev};
            walk(s, 48, 87, d->prev, live, i);
        } else {
            if (!toronto) {
                walk(s, 48, 114, d->prev, pct_of(d->prev, 15), i);
            }
            walk(s, reg_from, reg_to, pct_of(d->prev, 15), close, i);
            if (ses == STOCK_AFTER || ses == STOCK_OVERNIGHT) {
                int32_t live = pct_of(close, d->ext_pct);
                s->price = (opt_i32_t){true, live};
                s->base = (opt_i32_t){true, close};
                walk(s, 192, ses == STOCK_AFTER ? 216 : 240, close, live, i);
            } else {
                s->price = (opt_i32_t){true, close};
                s->base = (opt_i32_t){true, d->prev};
            }
        }
        s->chg = (opt_i32_t){true, s->price.v - s->base.v};
        s->pct = stocks_pct_of(s->price.v, s->base.v);
        if (ses == STOCK_AFTER || ses == STOCK_OVERNIGHT) {
            s->ref_price = (opt_i32_t){true, close};
            s->ref_pct = (opt_i32_t){true, d->day_pct};
            s->ref_is_close = true;
        } else {
            s->ref_price = (opt_i32_t){true, d->prev};
            s->ref_pct = (opt_i32_t){true, prev_pct};
        }
        s->day_low = (opt_i32_t){true, pct_of(d->prev, -120)};
        s->day_high = (opt_i32_t){true, larger(s->price.v, pct_of(d->prev, 140))};
        s->wk_low = (opt_i32_t){true, pct_of(d->prev, -3800)};
        s->wk_high = (opt_i32_t){true, larger(s->price.v, pct_of(d->prev, 1500))};
        s->ret_5d = (opt_i32_t){true, d->ret[0]};
        s->ret_3m = (opt_i32_t){true, d->ret[1]};
        s->ret_ytd = (opt_i32_t){true, d->ret[2]};
    }
    for (int i = 0; i < count; i++) {
        if (strcmp(symbols[i], chosen) == 0) {
            history(rec, &rec->s[i], index == PRESET_NEW ? 16 : 364);
            if (index == PRESET_MISSING) {
                remove_values(rec, &rec->s[i]);
            }
        }
    }
    return true;
}

/* ---- the symbol search ---- */

static const char FOUND[] =
    "{\"quotes\":[{\"symbol\":\"SHOP\",\"shortname\":\"Shopify Inc.\",\"quoteType\":\"EQUITY\"},"
    "{\"symbol\":\"SHOP.TO\",\"shortname\":\"SHOPIFY INC.\",\"quoteType\":\"EQUITY\"},"
    "{\"symbol\":\"SHOO\",\"shortname\":\"Steven Madden, Ltd.\",\"quoteType\":\"EQUITY\"},"
    "{\"symbol\":\"SCVL\",\"shortname\":\"Shoe Carnival, Inc.\",\"quoteType\":\"EQUITY\"}]}";
static const char FOUND_ONE[] = "{\"quotes\":[{\"symbol\":\"SHOP.TO\",\"shortname\":\"SHOPIFY INC.\",\"quoteType\":\"EQUITY\"}]}";

/* Runs on the search's own thread. */
static hal_http_result_t search_get(void *ctx, const hal_http_req_t *req, hal_http_sink_t sink, void *user)
{
    const hal_clock_t *clock = ctx;
    clock->sleep_ms(clock->ctx, 600);   /* long enough to see "Searching..." */
    const char *reply = strstr(req->url, "q=SHOP.") != nullptr   ? FOUND_ONE
                        : strstr(req->url, "q=SH") != nullptr    ? FOUND
                        : strstr(req->url, "/chart/ZZZ") != nullptr ? "{\"chart\":{\"result\":null}}"
                        : strstr(req->url, "/chart/") != nullptr
                            ? "{\"chart\":{\"result\":[{\"meta\":{\"regularMarketPrice\":42.5,\"longName\":\"Checked Company\"}}]}}"
                        : strstr(req->url, "q=BAD") != nullptr ? "not JSON"
                                                               : "{\"quotes\":[]}";
    (void)sink(user, reply, strlen(reply));
    return (hal_http_result_t){.err = HAL_HTTP_OK, .status = 200};
}

const hal_http_t *stocks_preset_search(const hal_clock_t *clock)
{
    static hal_http_t HTTP = {.get = search_get};
    HTTP.ctx = (void *)clock;
    return &HTTP;
}
