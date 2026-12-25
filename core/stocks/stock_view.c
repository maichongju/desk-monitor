#include "stocks/stock_view.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "clockfmt.h"
#include "stocks/market_days.h"
#include "stocks/yahoo.h"          /* the calendar helpers */

constexpr int DAY_MIN = 24 * 60;

stock_view_state_t stock_view_state(int listed, bool quoted, rec_freshness_t freshness, bool wifi_lost, uint32_t waited_ms)
{
    if (listed == 0) {
        return STOCK_VIEW_EMPTY;
    }
    if (quoted) {
        return freshness == REC_FRESH ? STOCK_VIEW_READY : STOCK_VIEW_OLD;
    }
    return wifi_lost ? STOCK_VIEW_NO_WIFI : waited_ms >= STOCK_WAIT_MS ? STOCK_VIEW_NO_ANSWER : STOCK_VIEW_LOADING;
}

const stock_t *stock_view_quote(const stocks_rec_t *rec, const char *symbol)
{
    for (int i = 0; i < rec->count; i++) {
        if (rec->s[i].have && strcmp(rec->s[i].symbol, symbol) == 0) {
            return &rec->s[i];
        }
    }
    return nullptr;
}

const char *stock_span_name(stock_span_t span)
{
    static const char *const NAMES[STOCK_SPAN_COUNT] = {"Today", "5 days", "3 months", "6 months", "52 weeks"};
    return NAMES[span];
}

/* ---- the day ---- */

static void start_chart(stock_chart_t *c)
{
    memset(c, 0, sizeof *c);
    c->base = NAN;
}

static int8_t direction_of(opt_i32_t change)
{
    return !change.valid ? 0 : change.v < 0 ? -1 : 1;
}

typedef struct {
    int from_min, to_min;   /* the hours drawn, minutes after midnight */
} stock_axis_t;

/* Adds a time where a session starts or ends, in order and once. Midnight is no such time. */
static void add_minute(stock_chart_t *c, int minute, stock_axis_t axis)
{
    int at = 0;
    while (at < c->labels && c->label[at].minute < minute) {
        at++;
    }
    bool known = at < c->labels && c->label[at].minute == minute;
    if (known || minute <= 0 || minute >= DAY_MIN || c->labels == STOCK_CHART_LABELS) {
        return;
    }
    memmove(&c->label[at + 1], &c->label[at], (size_t)(c->labels - at) * sizeof c->label[0]);
    c->label[at] = (stock_chart_label_t){.at = (float)(minute - axis.from_min) / (float)(axis.to_min - axis.from_min),
                                         .minute = (int16_t)minute};
    c->labels++;
}

static void bridge_gaps(stock_chart_t *c)
{
    int last = -1;
    for (int i = 0; i < c->count; i++) {
        if (isnan(c->values[i])) {
            continue;
        }
        for (int k = last + 1; last >= 0 && k < i; k++) {
            c->values[k] = c->values[last] + (c->values[i] - c->values[last]) * (float)(k - last) / (float)(i - last);
        }
        last = i;
    }
    if (last < 0) {
        c->note = "No prices for today yet";
    }
}

void stock_clock_text(char *buf, size_t cap, int minute, bool use24)
{
    if (use24) {
        snprintf(buf, cap, "%d:%02d", minute / 60, minute % 60);
        return;
    }
    char time[8], half[4];
    clockfmt_time(time, sizeof time, half, sizeof half, minute / 60, minute % 60, false);
    snprintf(buf, cap, "%s %s", time, half);
}

void stock_state_text(char *buf, size_t cap, const stock_t *s, bool use24)
{
    const char *word = stocks_session_word(s->session);
    if (s->session != STOCK_REGULAR || !s->hours.early) {
        snprintf(buf, cap, "%s", word);
        return;
    }
    char at[12];
    stock_clock_text(at, sizeof at, s->hours.close, use24);
    snprintf(buf, cap, "%s, closes %s", word, at);
}

void stock_chart_day(const stock_t *s, bool extended, stock_chart_t *c)
{
    start_chart(c);
    market_hours_t h = s->hours.close > s->hours.open ? s->hours : market_hours_until(stocks_market(s->symbol), MARKET_CLOSES);
    if (!extended) {
        h.pre = h.open;
        h.after = h.close;
    }
    /* On whole slots: a market elsewhere may keep other hours. */
    stock_axis_t axis = {.from_min = h.pre / STOCK_SLOT_MIN * STOCK_SLOT_MIN,
                         .to_min = (h.after + STOCK_SLOT_MIN - 1) / STOCK_SLOT_MIN * STOCK_SLOT_MIN};
    float span = (float)(axis.to_min - axis.from_min);
    const int TIMES[] = {h.pre, h.open, h.close, h.after};
    for (size_t i = 0; i < sizeof TIMES / sizeof TIMES[0]; i++) {
        add_minute(c, TIMES[i], axis);
    }
    c->open = (float)(h.open - axis.from_min) / span;
    c->close = h.close < h.after ? (float)(h.close - axis.from_min) / span : 0;
    int first = axis.from_min / STOCK_SLOT_MIN;
    c->count = (uint16_t)((axis.to_min - axis.from_min) / STOCK_SLOT_MIN);
    for (int i = 0; i < c->count; i++) {
        int32_t cents = s->series[first + i];
        c->values[i] = cents > 0 ? (float)cents : NAN;
    }
    bridge_gaps(c);
    c->base = s->base.valid ? (float)s->base.v : NAN;
    c->direction = direction_of(s->pct);
}

/* ---- the longer periods ---- */

typedef struct {
    size_t first, count;   /* of the closes */
    bool   full;           /* they reach back to the start of the period */
    bool   today;          /* the closes end before the day of the price, which is one more point */
} window_t;

static bool window_of(const stock_t *s, const stock_history_t *h, stock_span_t span, window_t *w)
{
    if (span == STOCK_SPAN_DAY || strcmp(h->symbol, s->symbol) != 0 ||
        !stocks_history_window(h, (stock_period_t)(span - STOCK_SPAN_5D), &w->first, &w->count, &w->full)) {
        return false;
    }
    w->today = s->price.valid && s->close_day > h->day[h->count - 1];
    if (w->today && w->full && span == STOCK_SPAN_5D) {   /* counted in days of trading, so it moves on with them */
        w->first++;
        w->count--;
    }
    return w->count + w->today > 1;
}

/* The newest close can be hours old, or a price of the moment it was fetched. */
static int32_t last_value(const stock_t *s, const stock_history_t *h)
{
    return s->price.valid ? s->price.v : h->close[h->count - 1];
}

opt_i32_t stock_span_change(const stock_t *s, const stock_history_t *h, stock_span_t span)
{
    window_t w;
    if (!window_of(s, h, span, &w) || !w.full) {
        return (opt_i32_t){};
    }
    return stocks_pct_of(last_value(s, h), h->close[w.first]);
}

static const char *const MONTHS[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

static stock_chart_label_t *add_words(stock_chart_t *c, float at)
{
    stock_chart_label_t *l = &c->label[c->labels++];
    *l = (stock_chart_label_t){.at = at, .minute = -1};
    return l;
}

/* The first trading day of every month, or of every third one. */
static void label_months(stock_chart_t *c, const uint16_t *day, int days, int step)
{
    int before = 0;
    for (int i = 0; i < days && c->labels < STOCK_CHART_LABELS; i++) {
        int y, m, d;
        yahoo_civil_from_days(day[i], &y, &m, &d);
        if (i > 0 && m != before && (m - 1) % step == 0) {
            snprintf(add_words(c, (float)i / (float)(c->count - 1))->text, sizeof c->label[0].text, "%s", MONTHS[m - 1]);
        }
        before = m;
    }
}

static void label_ends(stock_chart_t *c, const uint16_t *day)
{
    int y, m, d;
    yahoo_civil_from_days(day[0], &y, &m, &d);
    c->labels = 0;
    snprintf(add_words(c, 0)->text, sizeof c->label[0].text, "%d %s", d % 100, MONTHS[m - 1]);
    snprintf(add_words(c, 1)->text, sizeof c->label[0].text, "Today");
}

void stock_chart(const stock_t *s, const stock_history_t *h, stock_span_t span, bool extended, stock_chart_t *c)
{
    if (span == STOCK_SPAN_DAY) {
        stock_chart_day(s, extended, c);
        return;
    }
    start_chart(c);
    window_t w;
    if (!window_of(s, h, span, &w)) {
        c->note = "No past prices yet";
        return;
    }
    c->count = (uint16_t)(w.count + w.today);
    for (size_t i = 0; i < w.count; i++) {
        c->values[i] = (float)h->close[w.first + i];
    }
    int32_t start = h->close[w.first], last = last_value(s, h);
    c->values[c->count - 1] = (float)last;
    c->base = (float)start;
    c->direction = last < start ? -1 : 1;
    const uint16_t *day = &h->day[w.first];
    if (span != STOCK_SPAN_5D) {
        label_months(c, day, (int)w.count, span == STOCK_SPAN_52W ? 3 : 1);
    }
    if (c->labels < 2) {   /* five days, or a history too short to tell its months apart */
        label_ends(c, day);
    }
}

/* ---- the ranges and the reference close ---- */

stock_range_t stock_range(const stock_t *s, stock_span_t span)
{
    bool day = span == STOCK_SPAN_DAY;
    stock_range_t r = {.low = day ? s->day_low : s->wk_low, .high = day ? s->day_high : s->wk_high, .at = -1};
    if (r.low.valid && r.high.valid && s->price.valid) {
        int64_t from_low = (int64_t)s->price.v - r.low.v, all = (int64_t)r.high.v - r.low.v;
        if (all <= 0) {
            r.at = .5f;   /* one price so far */
        } else {
            r.at = from_low <= 0 ? 0 : from_low >= all ? 1 : (float)from_low / (float)all;
        }
    }
    return r;
}

const char *stock_reference_word(const stock_t *s)
{
    return s->ref_is_close ? "Close" : "Previous close";
}
