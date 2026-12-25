#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "stocks/stock_view.h"
#include "stocks/yahoo.h"

static stock_t         s;
static stock_history_t h;
static stock_chart_t   c;

static opt_i32_t v(int32_t x)
{
    return (opt_i32_t){.valid = true, .v = x};
}

static bool near(float a, float b)
{
    return fabsf(a - b) < .0005f;
}

/* `days` closes on weekdays that end on the given date, rising by 1.00 a day up to 300.00. */
static void fill_history(int y, int m, int d, int days)
{
    h = (stock_history_t){.symbol = "AAPL", .count = (uint16_t)days};
    int32_t day = yahoo_days_from_civil(y, m, d);
    for (int i = days - 1; i >= 0; i--) {
        h.day[i] = (uint16_t)day;
        h.close[i] = 30000 - (days - 1 - i) * 100;
        do {
            day--;
        } while ((day + 4) % 7 == 0 || (day + 4) % 7 == 6);   /* 1 January 1970 was a Thursday */
    }
    s.close_day = h.day[days - 1];
}

static void test_state(void)
{
    assert(stock_view_state(0, false, REC_OFFLINE, true, 0) == STOCK_VIEW_EMPTY);
    assert(stock_view_state(3, false, REC_FRESH, false, 0) == STOCK_VIEW_LOADING);   /* published, but without a price */
    assert(stock_view_state(3, false, REC_FRESH, false, STOCK_WAIT_MS) == STOCK_VIEW_NO_ANSWER);
    assert(stock_view_state(3, false, REC_OFFLINE, true, 0) == STOCK_VIEW_NO_WIFI);
    assert(stock_view_state(3, true, REC_FRESH, true, 0) == STOCK_VIEW_READY);       /* still good without Wi-Fi */
    assert(stock_view_state(3, true, REC_STALE, false, 0) == STOCK_VIEW_OLD);

    static stocks_rec_t rec = {.count = 2, .s = {{.symbol = "A", .have = true}, {.symbol = "B"}}};
    assert(stock_view_quote(&rec, "A") == &rec.s[0]);
    assert(stock_view_quote(&rec, "B") == nullptr && stock_view_quote(&rec, "C") == nullptr);
}

static void test_day(void)
{
    s = (stock_t){.symbol = "AAPL", .have = true, .price = v(10100), .base = v(10000), .pct = v(100)};
    stock_chart_day(&s, true, &c);
    assert(c.count == 16 * 12 && strcmp(c.note, "No prices for today yet") == 0);
    assert(near(c.open, 5.5f / 16) && near(c.close, 12.f / 16));
    /* A time where each session starts and ends: 4:00, 9:30, 16:00, 20:00. */
    assert(c.labels == 4 && c.label[0].minute == 240 && c.label[1].minute == 570 && c.label[2].minute == 960 && c.label[3].minute == 1200);
    assert(near(c.label[0].at, 0) && near(c.label[1].at, 5.5f / 16) && near(c.label[3].at, 1));

    s.series[4 * 12 + 2] = 10000;
    s.series[4 * 12 + 4] = 10200;
    s.series[21 * 12] = 1;   /* overnight is not drawn */
    stock_chart_day(&s, true, &c);
    assert(c.note == nullptr && isnan(c.values[1]) && c.values[2] == 10000 && isnan(c.values[5]));
    assert(near(c.values[3], 10100));   /* one missing price in between */
    assert(c.base == 10000 && c.direction == 1);

    stock_chart_day(&s, false, &c);   /* only regular hours */
    assert(c.count == 78 && c.open == 0 && c.close == 0 && c.labels == 2 && c.label[0].minute == 570);

    strcpy(s.symbol, "RY.TO");
    s.base = s.pct = (opt_i32_t){};
    stock_chart(&s, &h, STOCK_SPAN_DAY, true, &c);
    assert(c.count == 78 && c.labels == 2 && isnan(c.base) && c.direction == 0);
    s.pct = v(-1);
    stock_chart_day(&s, true, &c);
    assert(c.direction == -1);
}

static void test_short_day(void)
{
    char b[32];
    s = (stock_t){.symbol = "AAPL", .have = true, .session = STOCK_REGULAR, .hours = {240, 570, 780, 1020, true}};
    stock_chart_day(&s, true, &c);
    assert(c.count == 13 * 12 && near(c.open, 5.5f / 13) && near(c.close, 9.f / 13));
    assert(c.labels == 4 && c.label[2].minute == 780 && c.label[3].minute == 1020);
    stock_chart_day(&s, false, &c);
    assert(c.count == 42 && c.labels == 2 && c.label[1].minute == 780 && c.close == 0);
    stock_state_text(b, sizeof b, &s, true);
    assert(strcmp(b, "Open, closes 13:00") == 0);
    stock_state_text(b, sizeof b, &s, false);
    assert(strcmp(b, "Open, closes 1:00 PM") == 0);
    s.session = STOCK_AFTER;
    stock_state_text(b, sizeof b, &s, true);
    assert(strcmp(b, "After hours") == 0);
    s = (stock_t){.symbol = "AAPL", .session = STOCK_REGULAR, .hours = {240, 570, 960, 1200, false}};
    stock_state_text(b, sizeof b, &s, true);
    assert(strcmp(b, "Open") == 0);

    s.hours = (market_hours_t){0, 0, 1439, 1439, false};   /* around the clock */
    stock_chart_day(&s, true, &c);
    assert(c.count == STOCK_SLOTS);
}

static void test_periods(void)
{
    s = (stock_t){.symbol = "AAPL", .have = true, .price = v(30500)};
    fill_history(2026, 9, 25, 264);
    stock_chart(&s, &h, STOCK_SPAN_5D, true, &c);
    assert(c.count == 6 && c.values[0] == 29500 && c.values[4] == 29900 && c.values[5] == 30500);   /* ends at the live price */
    assert(c.base == 29500 && c.direction == 1 && c.open == 0);
    assert(c.labels == 2 && strcmp(c.label[0].text, "18 Sep") == 0 && strcmp(c.label[1].text, "Today") == 0);
    assert(stock_span_change(&s, &h, STOCK_SPAN_5D).v == stocks_pct_of(30500, 29500).v);

    /* The market has moved on a day since the closes came: one more point, and five days start a day later. */
    s.close_day++;
    stock_chart(&s, &h, STOCK_SPAN_5D, true, &c);
    assert(c.count == 6 && c.values[0] == 29600 && c.values[4] == 30000 && c.values[5] == 30500);
    stock_chart(&s, &h, STOCK_SPAN_52W, true, &c);
    assert(c.values[c.count - 2] == 30000 && c.values[c.count - 1] == 30500);
    s.close_day--;

    stock_chart(&s, &h, STOCK_SPAN_3M, true, &c);
    assert(c.labels == 3 && strcmp(c.label[0].text, "Jul") == 0 && strcmp(c.label[2].text, "Sep") == 0);
    stock_chart(&s, &h, STOCK_SPAN_6M, true, &c);
    assert(c.labels == 6 && strcmp(c.label[0].text, "Apr") == 0);
    stock_chart(&s, &h, STOCK_SPAN_52W, true, &c);
    assert(c.labels == 4 && strcmp(c.label[0].text, "Oct") == 0 && strcmp(c.label[1].text, "Jan") == 0 &&
           strcmp(c.label[3].text, "Jul") == 0);
    for (int i = 1; i < c.labels; i++) {
        assert(c.label[i].at > c.label[i - 1].at && c.label[i].at <= 1);
    }

    s.price = v(20000);
    stock_chart(&s, &h, STOCK_SPAN_3M, true, &c);
    assert(c.direction == -1 && stock_span_change(&s, &h, STOCK_SPAN_3M).v < 0);
    s.price = (opt_i32_t){};   /* no live price: the newest close */
    stock_chart(&s, &h, STOCK_SPAN_5D, true, &c);
    assert(c.values[5] == 30000);
}

static void test_short_history(void)
{
    s = (stock_t){.symbol = "AAPL", .have = true, .price = v(30100)};
    fill_history(2026, 9, 25, 12);
    stock_chart(&s, &h, STOCK_SPAN_52W, true, &c);
    assert(c.count == 12 && c.note == nullptr && c.labels == 2 && strcmp(c.label[0].text, "10 Sep") == 0);
    assert(!stock_span_change(&s, &h, STOCK_SPAN_3M).valid && !stock_span_change(&s, &h, STOCK_SPAN_52W).valid);
    assert(stock_span_change(&s, &h, STOCK_SPAN_5D).valid);

    strcpy(s.symbol, "MSFT");   /* the closes of another stock */
    stock_chart(&s, &h, STOCK_SPAN_6M, true, &c);
    assert(c.count == 0 && strcmp(c.note, "No past prices yet") == 0 && !stock_span_change(&s, &h, STOCK_SPAN_5D).valid);
}

static void test_ranges(void)
{
    s = (stock_t){.price = v(150), .day_low = v(100), .day_high = v(200), .wk_low = v(160), .wk_high = v(300)};
    stock_range_t r = stock_range(&s, STOCK_SPAN_DAY);
    assert(r.low.v == 100 && r.high.v == 200 && near(r.at, .5f));
    r = stock_range(&s, STOCK_SPAN_52W);
    assert(r.low.v == 160 && r.at == 0);   /* a price outside its range stays on the track */
    s.price = v(400);
    assert(stock_range(&s, STOCK_SPAN_52W).at == 1);
    s.day_high = v(100);
    assert(near(stock_range(&s, STOCK_SPAN_DAY).at, .5f));
    s.day_low = (opt_i32_t){};
    assert(stock_range(&s, STOCK_SPAN_DAY).at < 0);
    s.price = (opt_i32_t){};
    assert(stock_range(&s, STOCK_SPAN_52W).at < 0);

    assert(strcmp(stock_reference_word(&s), "Previous close") == 0);
    s.ref_is_close = true;
    assert(strcmp(stock_reference_word(&s), "Close") == 0);
    assert(strcmp(stock_span_name(STOCK_SPAN_52W), "52 weeks") == 0);
}

int main(void)
{
    test_state();
    test_day();
    test_short_day();
    test_periods();
    test_short_history();
    test_ranges();
    printf("test_stock_view: ok\n");
    return 0;
}
