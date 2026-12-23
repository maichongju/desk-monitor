#include <assert.h>
#include <stdio.h>

#include "manual_clock.h"

static uint32_t g_now;
static uint32_t fake_now(void *ctx)
{
    (void)ctx;
    return g_now;
}
static const hal_clock_t fake = {.now_ms = fake_now};

static wall_time_t wt(int y, int mo, int d, int h, int mi, int s)
{
    return (wall_time_t){.year = y, .month = mo, .day = d, .hour = h, .minute = mi, .second = s};
}

static void expect(const wall_time_t *t, int y, int mo, int d, int h, int mi, int s, int wd)
{
    if (t->year != y || t->month != mo || t->day != d || t->hour != h || t->minute != mi || t->second != s ||
        t->weekday != wd) {
        printf("FAIL got %04d-%02d-%02d %02d:%02d:%02d wd %d, want %04d-%02d-%02d %02d:%02d:%02d wd %d\n", t->year,
               t->month, t->day, t->hour, t->minute, t->second, t->weekday, y, mo, d, h, mi, s, wd);
        assert(false);
    }
}

int main(void)
{
    manual_clock_t c;
    wall_time_t    t;
    manual_clock_init(&c, &fake);
    assert(!(g_now = 0, manual_clock_get(&c, &t)));   /* never set */

    /* Leap years and month lengths. */
    assert(manual_clock_days_in_month(2024, 2) == 29 && manual_clock_days_in_month(2026, 2) == 28);
    assert(manual_clock_days_in_month(2100, 2) == 28 && manual_clock_days_in_month(2000, 2) == 29);
    assert(manual_clock_days_in_month(2026, 4) == 30 && manual_clock_days_in_month(2026, 12) == 31);
    assert(manual_clock_days_in_month(2026, 0) == 0 && manual_clock_days_in_month(2026, 13) == 0);

    /* Validation: nothing changes on a bad value. */
    wall_time_t bad[] = {wt(2026, 2, 29, 0, 0, 0), wt(2026, 13, 1, 0, 0, 0), wt(2026, 1, 1, 24, 0, 0),
                         wt(2026, 1, 1, 0, 60, 0), wt(2024, 12, 31, 0, 0, 0), wt(2100, 1, 1, 0, 0, 0)};
    for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        assert(!(g_now = 0, manual_clock_set(&c, &bad[i])));
    }
    assert(!(g_now = 0, manual_clock_get(&c, &t)));

    /* A known date: Wednesday 2026-11-04 14:07 (the weekday check uses a real calendar). */
    wall_time_t a = wt(2026, 11, 4, 14, 7, 0);
    assert((g_now = 1000, manual_clock_set(&c, &a)));
    assert((g_now = 1000, manual_clock_get(&c, &t)));
    expect(&t, 2026, 11, 4, 14, 7, 0, 3);

    /* It runs: 59 s later still 14:07, one more second and it is 14:08. */
    assert((g_now = 1000 + 59'999, manual_clock_get(&c, &t)));
    expect(&t, 2026, 11, 4, 14, 7, 59, 3);
    assert((g_now = 1000 + 60'000, manual_clock_get(&c, &t)));
    expect(&t, 2026, 11, 4, 14, 8, 0, 3);

    /* Midnight rolls the date, a month end rolls the month, new year rolls the year, leap day exists. */
    wall_time_t b = wt(2026, 12, 31, 23, 59, 59);
    assert((g_now = 0, manual_clock_set(&c, &b)));
    assert((g_now = 1000, manual_clock_get(&c, &t)));
    expect(&t, 2027, 1, 1, 0, 0, 0, 5);
    wall_time_t l = wt(2028, 2, 28, 23, 59, 59);
    assert((g_now = 0, manual_clock_set(&c, &l)));
    assert((g_now = 1000, manual_clock_get(&c, &t)));
    expect(&t, 2028, 2, 29, 0, 0, 0, 2);
    assert((g_now = 1000 + 86'400'000u, manual_clock_get(&c, &t)));
    expect(&t, 2028, 3, 1, 0, 0, 0, 3);

    /* The ms counter wraps after 49.7 days; polling across the wrap keeps the time. */
    wall_time_t w = wt(2026, 6, 1, 12, 0, 0);
    uint32_t    near_wrap = 0xFFFFFFFFu - 500u;
    assert((g_now = near_wrap, manual_clock_set(&c, &w)));
    assert((g_now = near_wrap + 400u, manual_clock_get(&c, &t)));
    expect(&t, 2026, 6, 1, 12, 0, 0, 1);
    assert((g_now = near_wrap + 2500u, manual_clock_get(&c, &t)));   /* wrapped to a small number */
    expect(&t, 2026, 6, 1, 12, 0, 2, 1);

    /* Across a restart: the time is taken up again to the millisecond, and it is not a new setting. */
    wall_time_t r = wt(2026, 12, 22, 18, 30, 0);
    g_now = 5000;
    assert(manual_clock_set(&c, &r));
    g_now = 5000 + 1500;
    int64_t kept = manual_clock_local_ms(&c);
    uint32_t revision = c.revision;
    manual_clock_t after;
    g_now = 300;
    manual_clock_init(&after, c.clock);
    assert(manual_clock_local_ms(&after) == 0);
    assert(!manual_clock_restore(&after, 0) && !manual_clock_restore(&after, -1) && !after.set);   /* 1970: no real time */
    assert(manual_clock_restore(&after, kept));
    assert(after.revision == 0 && revision > 0);
    assert(manual_clock_local_ms(&after) == kept);
    g_now = 300 + 500;
    assert(manual_clock_get(&after, &t));
    expect(&t, 2026, 12, 22, 18, 30, 2, 2);

    printf("test_manual_clock: ok\n");
    return 0;
}
