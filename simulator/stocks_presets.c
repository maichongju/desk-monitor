#include "stocks_presets.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    const char *symbol, *name;
    int32_t     prev;       /* previous close, cents */
    int32_t     day_pct;    /* today's regular-session change, hundredths of a percent */
    int32_t     ext_pct;    /* the extended-hours move from today's close, hundredths of a percent */
    int32_t     ret[3];     /* 5D, 3M, YTD */
} demo_t;

static const demo_t DEMO[STOCKS_MAX] = {
    {"AAPL",  "Apple",         22756,   80,   14, {120, 640, 1820}},
    {"NVDA",  "Nvidia",        14292, -120,  -29, {-210, 10820, 14630}},
    {"MSFT",  "Microsoft",     41720,   30,    4, {80, 410, 1260}},
    {"GOOG", "Alphabet",      17220,   50,   -6, {-40, 530, 2210}},
    {"TSLA",  "Tesla",         25380, -210,  -49, {-380, -1250, 840}},
    {"AMZN",  "Amazon",        19620,  110,   20, {150, 780, 1490}},
    {"BRK.A", "Berkshire",  71245000,  -10,    2, {20, 210, 940}},
    {"RY.TO", "Royal Bank",    28310,   80,    0, {60, 330, 1180}},
};

static const char *const NAMES[STOCKS_PRESET_COUNT] = {"open", "pre-market", "after hours", "overnight", "closed"};

const char *stocks_preset_name(int index)
{
    return index >= 0 && index < STOCKS_PRESET_COUNT ? NAMES[index] : "?";
}

static int32_t pct_of(int32_t base, int32_t hundredths)
{
    return (int32_t)llround((double)base * (1.0 + hundredths / 10000.0));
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

/* A year of weekdays ending 2026-12-22 for the first stock (the one selected at start), ending at its price. */
static void history(stocks_rec_t *rec)
{
    const stock_t *s = &rec->s[0];
    stock_history_t *h = &rec->history;
    memcpy(h->symbol, s->symbol, sizeof h->symbol);
    constexpr int LAST = 20'809;   /* days since 1970 */
    int32_t end = s->price.v;
    for (int day = LAST - 364; day <= LAST && h->count < STOCK_HISTORY_MAX; day++) {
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

bool stocks_preset_fill(int index, stocks_rec_t *rec)
{
    if (index < 0 || index >= STOCKS_PRESET_COUNT) {
        return false;
    }
    memset(rec, 0, sizeof *rec);
    rec->count = STOCKS_MAX;
    static const stock_session_t SESSION[STOCKS_PRESET_COUNT] = {STOCK_REGULAR, STOCK_PRE, STOCK_AFTER,
                                                                  STOCK_OVERNIGHT, STOCK_CLOSED};
    for (int i = 0; i < STOCKS_MAX; i++) {
        const demo_t *d = &DEMO[i];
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
        int32_t close = pct_of(d->prev, d->day_pct);
        int32_t prev_pct = (i * 37) % 180 - 60;   /* yesterday's own change, for the close block */

        /* 4:00 is slot 48, 9:30 slot 114, 16:00 slot 192, 20:00 slot 240 */
        int reg_from = 114, reg_to = 192;
        if (ses == STOCK_REGULAR) {
            s->price = (opt_i32_t){true, close};
            s->base = (opt_i32_t){true, d->prev};
            walk(s, 48, 114, d->prev, pct_of(d->prev, -20), i);
            walk(s, 114, 156, pct_of(d->prev, -20), close, i);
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
        s->day_high = (opt_i32_t){true, pct_of(d->prev, 140)};
        s->wk_low = (opt_i32_t){true, pct_of(d->prev, -3800)};
        s->wk_high = (opt_i32_t){true, pct_of(d->prev, 1500)};
        s->ret_5d = (opt_i32_t){true, d->ret[0]};
        s->ret_3m = (opt_i32_t){true, d->ret[1]};
        s->ret_ytd = (opt_i32_t){true, d->ret[2]};
    }
    history(rec);
    return true;
}
