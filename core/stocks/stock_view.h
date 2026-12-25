/* What the Stocks page shows and how it reads: its state, the chart of each period with its times, the change over a
 * period, the place of the price in a range and the reference close. The page only places it. Pure C, no LVGL. */
#ifndef STOCK_VIEW_H
#define STOCK_VIEW_H

#include "base/rec.h"
#include "stocks/stocks.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum : uint8_t {
    STOCK_VIEW_LOADING,
    STOCK_VIEW_READY,
    STOCK_VIEW_OLD,         /* dimmed, with its age */
    STOCK_VIEW_EMPTY,       /* no stock on the list */
    STOCK_VIEW_NO_WIFI,     /* nothing yet, and nothing will come */
    STOCK_VIEW_NO_ANSWER,   /* nothing yet after STOCK_WAIT_MS: say so instead of loading for ever */
} stock_view_state_t;

constexpr uint32_t STOCK_WAIT_MS = 20'000;

/* `listed`: how many stocks are on the list. `quoted`: one of them has a price. `waited_ms`: how long the page has been
 * on screen. */
stock_view_state_t stock_view_state(int listed, bool quoted, rec_freshness_t freshness, bool wifi_lost, uint32_t waited_ms);

/* The quote of `symbol`, or nullptr while it has none. By name: after the list changed, the record can keep the old order
 * until the next fetch. */
const stock_t *stock_view_quote(const stocks_rec_t *rec, const char *symbol);

/* The five period tiles, left to right. */
typedef enum : uint8_t { STOCK_SPAN_DAY, STOCK_SPAN_5D, STOCK_SPAN_3M, STOCK_SPAN_6M, STOCK_SPAN_52W, STOCK_SPAN_COUNT } stock_span_t;

const char *stock_span_name(stock_span_t span);

constexpr int STOCK_CHART_LABELS = 8;

typedef struct {
    float   at;         /* its place, as a share of the width */
    int16_t minute;     /* a time of day, minutes after midnight; -1: `text` holds the words */
    char    text[8];    /* "15 Dec", "Today", "Oct" */
} stock_chart_label_t;

typedef struct {
    float               values[STOCK_SLOTS];   /* cents, evenly spaced; NAN before the first and after the last price */
    uint16_t            count;
    float               base;                  /* the dashed line; NAN for none */
    float               open, close;           /* the day outside regular hours lies before and after these shares; 0 for none */
    int8_t              direction;             /* 1 up, -1 down, 0 unknown */
    uint8_t             labels;
    stock_chart_label_t label[STOCK_CHART_LABELS];
    const char         *note;                  /* what to say in place of a line, or nullptr */
} stock_chart_t;

static_assert(STOCK_HISTORY_MAX + 1 <= STOCK_SLOTS);   /* and today */

/* A time of day, "16:00" or "4:00 PM". */
void stock_clock_text(char *buf, size_t cap, int minute, bool use24);

/* What the market of `s` does: "Open", "Pre-market", "After hours", "Overnight" or "Closed", and on a short day "Open, closes
 * 13:00". The time is the exchange's own, as under the chart. */
void stock_state_text(char *buf, size_t cap, const stock_t *s, bool use24);

/* The day of `s` from its first session to its last, overnight left out (there is only a price for it); a missing price in between is bridged. `extended` is the setting
 * for the hours before and after. */
void stock_chart_day(const stock_t *s, bool extended, stock_chart_t *out);

/* The chart of any period. The longer ones are the daily closes in `h`, with the live price in place of the last one. `h`
 * may hold the closes of another stock: then there are none yet. A short history is drawn as far as it goes. */
void stock_chart(const stock_t *s, const stock_history_t *h, stock_span_t span, bool extended, stock_chart_t *out);

/* The change over a period, hundredths of a percent, from the same values as its chart. Invalid while the closes are not
 * there, or do not reach back that far. Not for STOCK_SPAN_DAY. */
opt_i32_t stock_span_change(const stock_t *s, const stock_history_t *h, stock_span_t span);

/* The day's range, or the 52 weeks'. */
typedef struct {
    opt_i32_t low, high;
    float     at;       /* where the price stands, 0 to 1; negative when unknown */
} stock_range_t;

stock_range_t stock_range(const stock_t *s, stock_span_t span);

/* Which close the block at the right of the price shows: "Close" (today's, after hours and overnight) or "Previous close". */
const char *stock_reference_word(const stock_t *s);

#ifdef __cplusplus
}
#endif
#endif
