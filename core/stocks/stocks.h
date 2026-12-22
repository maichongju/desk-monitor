/* Stock data as the Stocks page shows it: the record kept in the store, number formatting by the
 * rules of design.md ("Detail layout"), the market a symbol belongs to, and the session table that
 * the chart axis is worked out from. Pure C, no LVGL, no platform headers.
 *
 * Prices are whole cents and percents are hundredths of a percent, in the stock's own currency.
 * A missing value is invalid, never 0. */
#ifndef STOCKS_H
#define STOCKS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

constexpr int STOCKS_MAX = 8;
constexpr int STOCK_SYMBOL_MAX = 12;   /* with the terminator; "BRK.A", "RY.TO" */
constexpr int STOCK_NAME_MAX = 40;
constexpr int STOCK_SLOTS = 288;       /* 5-minute slots in an exchange day, 0:00 to 24:00 */
constexpr int STOCK_SLOT_MIN = 5;

typedef struct {
    bool    valid;
    int32_t v;
} opt_i32_t;

typedef enum : uint8_t {
    STOCK_CLOSED = 0,
    STOCK_PRE,
    STOCK_REGULAR,
    STOCK_AFTER,
    STOCK_OVERNIGHT
} stock_session_t;

typedef struct {
    char            symbol[STOCK_SYMBOL_MAX];
    char            name[STOCK_NAME_MAX];
    char            currency[4];        /* "USD", "CAD"; from the reply, else from the symbol */
    bool            have;               /* a quote has arrived for this symbol */
    stock_session_t session;
    opt_i32_t       price;              /* the live price: regular, pre, after or overnight */
    opt_i32_t       chg, pct;           /* live change against `base`, cents and hundredths of a percent */
    opt_i32_t       base;               /* what the change is measured from; the dashed line on the trend */
    opt_i32_t       ref_price, ref_pct; /* the close block: its price and its own day's change */
    bool            ref_is_close;       /* "close" (after hours, overnight); otherwise "prev close" */
    opt_i32_t       day_low, day_high;
    opt_i32_t       wk_low, wk_high;
    opt_i32_t       ret_5d, ret_3m, ret_ytd;   /* hundredths of a percent */
    int32_t         close_day;          /* exchange-local day (days since 1970) of the last regular trade; 0 = unknown */
    int32_t         gmtoff;             /* the exchange's offset from UTC in seconds right now; 0 = unknown */
    int32_t         series[STOCK_SLOTS];       /* cents by 5-minute slot of the exchange day, 0 = no point */
} stock_t;

/* ---- daily closes, for the charts longer than a day ---- */

constexpr int STOCK_HISTORY_MAX = 270;   /* a year has about 252 trading days */

/* Oldest first, ending on the day of the last regular trade known when it was fetched. A day without a close
 * (a holiday, a gap in the reply) has no entry, so `day` says where each close belongs. */
typedef struct {
    char     symbol[STOCK_SYMBOL_MAX];   /* whose closes; empty = none yet */
    uint16_t count;                      /* 0 = none */
    uint16_t day[STOCK_HISTORY_MAX];     /* exchange-local day, days since 1970 */
    int32_t  close[STOCK_HISTORY_MAX];   /* cents */
} stock_history_t;

typedef enum : uint8_t { STOCK_PERIOD_5D, STOCK_PERIOD_3M, STOCK_PERIOD_6M, STOCK_PERIOD_52W } stock_period_t;

/* The part of the history a chart of `period` draws: close[*first] .. close[*first + *count - 1], ending at the
 * newest. 5D is six closes (five changes); 3M and 6M start at the last close on or before that date; 52W holds the
 * closes of the last 364 days. `full` is false when the history starts too late for the period (a new listing),
 * and the window then holds all there is. False, with nothing written, when there is no history. */
[[nodiscard]] bool stocks_history_window(const stock_history_t *h, stock_period_t period, size_t *first,
                                         size_t *count, bool *full);

/* STORE_STOCKS. Entries follow the watchlist order; an entry without `have` is still loading or failed. */
typedef struct {
    uint8_t count;
    stock_t s[STOCKS_MAX];
    stock_history_t history;   /* of the selected stock (the first while none is): check `history.symbol` */
} stocks_rec_t;

typedef enum : uint8_t { MARKET_US, MARKET_TORONTO } stock_market_t;

/* The ".TO" suffix is the only exchange indicator; everything else counts as a US listing. */
stock_market_t stocks_market(const char *symbol);

/* Currency for a symbol when the reply does not say: CAD for Toronto, else USD. */
const char *stocks_default_currency(const char *symbol);

/* A symbol as typed or stored: letters, digits, '.', '-' and '^', 1 to STOCK_SYMBOL_MAX - 1
 * characters. Rewrites `s` in upper case and returns whether it is valid. */
[[nodiscard]] bool stocks_symbol_normalize(char *s);

/* ---- number formatting (design.md: nothing may need more than six characters in a price) ---- */

/* Two decimals below 1000, one below 10000, none above: "187.23", "1423.5", "712450". */
size_t stocks_fmt_price(char *buf, size_t cap, int32_t cents);

/* Signed money change in the same rule as the price: "+1.23", "-12.5". */
size_t stocks_fmt_change(char *buf, size_t cap, int32_t cents);

/* Signed percent: two decimals below 100, one below 1000, none above: "+1.23%", "-108.2%", "+1234%". */
size_t stocks_fmt_pct(char *buf, size_t cap, int32_t hundredths);

/* The same percent without its sign, for rows where an arrow shows the direction: "1.23%". */
size_t stocks_fmt_pct_abs(char *buf, size_t cap, int32_t hundredths);

/* A return (5D, 3M, YTD) without its sign: one decimal below 1000, none above: "1.2%", "108.2%". */
size_t stocks_fmt_return(char *buf, size_t cap, int32_t hundredths);

/* Change from `base` to `value` in hundredths of a percent, rounded half away from zero; invalid for a
 * base of 0 or less. */
opt_i32_t stocks_pct_of(int32_t value, int32_t base);

/* ---- sessions and the chart axis ---- */

/* One row per stretch of the day. A session that crosses midnight is two rows (overnight is 20:00 to
 * 24:00 and 0:00 to 4:00). `days` has bit 0 for Sunday .. bit 6 for Saturday. */
typedef struct {
    stock_session_t session;
    uint16_t        from_min, to_min;   /* minutes after local midnight in the exchange time zone */
    uint8_t         days;
    bool            series;             /* the provider gives points for it; otherwise the device samples */
} session_row_t;

constexpr uint8_t DAYS_MON_FRI = 0x3E;
constexpr uint8_t DAYS_SUN_THU = 0x1F;

typedef struct {
    uint16_t from_min, to_min;   /* the span drawn, minutes after midnight; to_min > from_min */
} stock_axis_t;

/* Which session a local time belongs to, or STOCK_CLOSED. `weekday` is 0 Sunday .. 6 Saturday. */
stock_session_t stocks_session_at(const session_row_t *rows, size_t n, int weekday, int minute);

/* Which sessions a provider draws on the trend: a bit per stock_session_t. The session times above are
 * the market's own and the same for every provider; this is the provider's choice (Yahoo US: pre-market,
 * regular and after hours; Yahoo Toronto: regular). A session is added here when the provider can give its
 * history, for example overnight if a source for it turns up. */
#define STOCK_SESSION_BIT(s) ((uint8_t)(1u << (s)))

/* The span of the table's rows whose session is in `trend`. `extended` is the user's pre-market and
 * after-hours switch: with it off only the regular session counts. Falls back to 9:30 to 16:00 if no row
 * qualifies. */
stock_axis_t stocks_axis(const session_row_t *rows, size_t n, uint8_t trend, bool extended);

/* Plain word for the state: "Open", "Pre-market", "After hours", "Overnight", "Closed". */
const char *stocks_session_word(stock_session_t s);

#ifdef __cplusplus
}
#endif
#endif
