/* The sleep rules, one row each: what the screen shows after it was left alone under given settings. */
#include <stdio.h>

#include "screen_power.h"

static int failures;
#define CHECK(c)                                                     \
    do {                                                             \
        if (!(c)) {                                                  \
            printf("FAIL line %d: %s\n", __LINE__, #c);              \
            failures++;                                              \
        }                                                            \
    } while (0)

#define MIN 60'000u
#define AT(h, m) ((h) * 60 + (m))

/* The defaults: sleep 5 min, night 00:00-06:00, bedside clock 23:00-07:00. */
static const screen_power_in_t DEFAULTS = {.minute = AT(12, 0), .sleep_s = 300, .night_on = true, .night_from = 0,
                                           .night_to = 360, .clock_on = true, .clock_from = 1380, .clock_to = 420};

typedef struct {
    const char   *name;
    int           minute;
    uint32_t      idle_ms;
    int32_t       sleep_s;
    bool          night, clock, focus, code, busy;
    screen_show_t show;
    screen_off_by_t by;
    int           line;
} row_t;

#define ROW(...) {__VA_ARGS__, .line = __LINE__}

static void table(void)
{
    static const row_t ROWS[] = {
        ROW("day, just touched", AT(12, 0), 0, 300, true, true, false, false, false, SCREEN_PAGES, 0),
        ROW("day, not long enough", AT(12, 0), 5 * MIN - 1, 300, true, true, false, false, false, SCREEN_PAGES, 0),
        ROW("day, sleeps", AT(12, 0), 5 * MIN, 300, true, true, false, false, false, SCREEN_OFF, SCREEN_OFF_BY_IDLE),
        ROW("sleep never", AT(12, 0), 600 * MIN, 0, true, true, false, false, false, SCREEN_PAGES, 0),
        ROW("sleeps over Settings", AT(12, 0), 5 * MIN, 300, true, true, false, false, true, SCREEN_OFF, SCREEN_OFF_BY_IDLE),
        ROW("focus keeps it on", AT(12, 0), 600 * MIN, 300, true, true, true, false, false, SCREEN_PAGES, 0),
        ROW("focus keeps it on at night", AT(2, 0), 600 * MIN, 300, true, true, true, false, false, SCREEN_PAGES, 0),
        ROW("a code keeps it on", AT(12, 0), 9 * MIN, 60, true, true, false, true, true, SCREEN_PAGES, 0),
        ROW("a code keeps it on at night", AT(2, 0), 9 * MIN, 300, true, false, false, true, false, SCREEN_PAGES, 0),
        ROW("night, just touched", AT(2, 0), MIN - 1, 300, true, true, false, false, false, SCREEN_PAGES, 0),
        ROW("night, off after a minute", AT(2, 0), MIN, 300, true, false, false, false, false, SCREEN_OFF, SCREEN_OFF_BY_NIGHT),
        ROW("night wins over the clock", AT(2, 0), MIN, 300, true, true, false, false, false, SCREEN_OFF, SCREEN_OFF_BY_NIGHT),
        ROW("night, off with sleep never", AT(2, 0), MIN, 0, true, false, false, false, false, SCREEN_OFF, SCREEN_OFF_BY_NIGHT),
        ROW("night, off over Settings", AT(2, 0), MIN, 300, true, true, false, false, true, SCREEN_OFF, SCREEN_OFF_BY_NIGHT),
        ROW("night starts at its first minute", AT(0, 0), MIN, 300, true, false, false, false, false, SCREEN_OFF,
            SCREEN_OFF_BY_NIGHT),
        ROW("night is over at its last", AT(6, 0), MIN, 300, true, false, false, false, false, SCREEN_PAGES, 0),
        ROW("night turned off", AT(2, 0), MIN, 300, false, false, false, false, false, SCREEN_PAGES, 0),
        ROW("clock hours, clock after a minute", AT(23, 30), MIN, 300, true, true, false, false, false, SCREEN_CLOCK, 0),
        ROW("clock hours across midnight", AT(6, 30), MIN, 300, true, true, false, false, false, SCREEN_CLOCK, 0),
        ROW("clock stays, no sleep", AT(23, 30), 60 * MIN, 300, true, true, false, false, false, SCREEN_CLOCK, 0),
        ROW("no sleep while the clock is due", AT(23, 30), 30'000, 10, true, true, false, false, false, SCREEN_PAGES, 0),
        ROW("clock hours, Settings sleeps", AT(23, 30), 5 * MIN, 300, true, true, false, false, true, SCREEN_OFF,
            SCREEN_OFF_BY_IDLE),
        ROW("clock hours, focus stays", AT(23, 30), 60 * MIN, 300, true, true, true, false, false, SCREEN_PAGES, 0),
        ROW("unknown time: no night, no clock", -1, 4 * MIN, 300, true, true, false, false, false, SCREEN_PAGES, 0),
        ROW("unknown time: sleep still counts", -1, 5 * MIN, 300, true, true, false, false, false, SCREEN_OFF,
            SCREEN_OFF_BY_IDLE),
    };
    for (size_t i = 0; i < sizeof ROWS / sizeof ROWS[0]; i++) {
        const row_t *r = &ROWS[i];
        screen_power_in_t in = DEFAULTS;
        in.minute = r->minute;
        in.idle_ms = r->idle_ms;
        in.sleep_s = r->sleep_s;
        in.night_on = r->night;
        in.clock_on = r->clock;
        in.focus = r->focus;
        in.code = r->code;
        in.busy = r->busy;
        screen_power_t p;
        screen_power_init(&p, 0);
        screen_show_t show = screen_power_run(&p, &in, 700 * MIN);
        if (show != r->show || (show == SCREEN_OFF && p.by != r->by)) {
            printf("FAIL line %d (%s): show %d by %d\n", r->line, r->name, (int)show, (int)p.by);
            failures++;
        }
    }
    /* The same time twice is never. */
    screen_power_in_t in = DEFAULTS;
    in.night_from = in.night_to = AT(2, 0);
    in.clock_on = false;
    in.minute = AT(2, 0);
    in.idle_ms = 2 * MIN;
    screen_power_t p;
    screen_power_init(&p, 0);
    CHECK(screen_power_run(&p, &in, 2 * MIN) == SCREEN_PAGES);
}

static screen_power_in_t in;
static screen_power_t    p;
static uint32_t          now;

/* `ms` pass without a touch, at `minute` of the day. */
static screen_show_t after(uint32_t ms, int minute)
{
    now += ms;
    in.idle_ms += ms;
    in.minute = minute;
    return screen_power_run(&p, &in, now);
}

static void touch(void)
{
    in.idle_ms = 0;
    screen_power_touch(&p, now);
}

static void start(uint32_t at)
{
    now = at;
    in = DEFAULTS;
    screen_power_init(&p, now);
}

static void by_hand(void)
{
    start(0);
    screen_power_set(&p, SCREEN_OFF, now);
    CHECK(after(MIN, AT(23, 30)) == SCREEN_OFF);   /* not for the clock's hours */
    CHECK(after(MIN, AT(3, 0)) == SCREEN_OFF);
    CHECK(after(MIN, AT(8, 0)) == SCREEN_OFF);     /* nor for the end of the night */
    touch();
    CHECK(after(1000, AT(8, 0)) == SCREEN_PAGES);
}

static void whole_night(void)
{
    start(0);
    in.clock_on = false;
    CHECK(after(MIN, AT(23, 59)) == SCREEN_PAGES);
    CHECK(after(MIN, AT(0, 0)) == SCREEN_OFF);
    touch();
    CHECK(after(59'000, AT(3, 0)) == SCREEN_PAGES);
    CHECK(after(1000, AT(3, 1)) == SCREEN_OFF);
    CHECK(after(MIN, -1) == SCREEN_OFF);           /* the time got lost: stays off */
    CHECK(after(MIN, AT(6, 0)) == SCREEN_PAGES);   /* the hours turned it off, so their end turns it on */
    CHECK(after(5 * MIN - 1000, AT(6, 5)) == SCREEN_PAGES);   /* and the sleep time starts anew */
    CHECK(after(1000, AT(6, 5)) == SCREEN_OFF);
    CHECK(p.by == SCREEN_OFF_BY_IDLE);
}

static void night_setting_off(void)
{
    start(0);
    CHECK(after(MIN, AT(3, 0)) == SCREEN_OFF);
    in.night_on = false;
    in.clock_on = false;
    CHECK(after(1000, -1) == SCREEN_PAGES);
}

static void slept_before_the_night(void)
{
    start(0);
    in.clock_on = false;
    CHECK(after(5 * MIN, AT(20, 0)) == SCREEN_OFF);
    CHECK(after(MIN, AT(1, 0)) == SCREEN_OFF);
    CHECK(after(MIN, AT(6, 0)) == SCREEN_OFF);   /* the hours did not turn it off */
}

static void bedside_evening(void)
{
    start(0);
    CHECK(after(5 * MIN, AT(20, 0)) == SCREEN_OFF);
    CHECK(after(MIN, AT(23, 0)) == SCREEN_CLOCK);   /* the clock's hours wake a sleeping screen */
    CHECK(after(MIN, AT(0, 0)) == SCREEN_OFF);      /* the night wins */
    CHECK(after(MIN, AT(6, 0)) == SCREEN_CLOCK);    /* straight back to the clock */
    CHECK(after(MIN, AT(7, 0)) == SCREEN_PAGES);    /* its hours are over */
    CHECK(after(5 * MIN - 1000, AT(7, 5)) == SCREEN_PAGES);
    CHECK(after(1000, AT(7, 5)) == SCREEN_OFF);
    touch();
    CHECK(after(1000, AT(7, 6)) == SCREEN_PAGES);
}

/* "Bedside" in the menu: the clock by hand, which the clock's own setting and hours do not end. */
static void clock_by_hand(void)
{
    start(0);
    in.clock_on = false;
    screen_power_set(&p, SCREEN_CLOCK, now);
    CHECK(after(1000, AT(12, 0)) == SCREEN_CLOCK);   /* switched off and in the middle of the day */
    CHECK(after(60 * MIN, AT(13, 0)) == SCREEN_CLOCK);   /* past the sleep time */
    CHECK(after(MIN, -1) == SCREEN_CLOCK);           /* the time got lost */
    touch();
    CHECK(after(1000, AT(13, 1)) == SCREEN_PAGES);

    start(0);
    screen_power_set(&p, SCREEN_CLOCK, now);
    CHECK(after(MIN, AT(22, 0)) == SCREEN_CLOCK);
    CHECK(after(MIN, AT(23, 30)) == SCREEN_CLOCK);
    CHECK(after(MIN, AT(7, 0)) == SCREEN_CLOCK);     /* the end of the automatic hours */
    in.clock_on = false;
    CHECK(after(MIN, AT(8, 0)) == SCREEN_CLOCK);     /* and the switch */

    start(0);                                        /* unknown time from the start */
    screen_power_set(&p, SCREEN_CLOCK, now);
    CHECK(after(10 * MIN, -1) == SCREEN_CLOCK);

    /* The night turns it off as it does the automatic clock, and its end does what it does after any night. */
    start(0);
    screen_power_set(&p, SCREEN_CLOCK, now);
    CHECK(after(MIN, AT(23, 59)) == SCREEN_CLOCK);
    CHECK(after(1000, AT(0, 0)) == SCREEN_OFF);
    CHECK(p.by == SCREEN_OFF_BY_NIGHT);
    CHECK(after(MIN, AT(6, 0)) == SCREEN_CLOCK);     /* still the clock's hours */
    CHECK(after(MIN, AT(7, 0)) == SCREEN_PAGES);     /* an automatic clock again: its hours end it */

    /* Started during the night: the clock for a minute, then off. */
    start(0);
    screen_power_set(&p, SCREEN_CLOCK, now);
    CHECK(after(59'000, AT(2, 0)) == SCREEN_CLOCK);
    CHECK(after(1000, AT(2, 1)) == SCREEN_OFF);

    /* A Focus timer: the clock may be started; it stays when the time is up, and keeps the night away. */
    start(0);
    in.focus = true;
    screen_power_set(&p, SCREEN_CLOCK, now);
    CHECK(after(30 * MIN, AT(12, 0)) == SCREEN_CLOCK);
    CHECK(after(30 * MIN, AT(2, 0)) == SCREEN_CLOCK);

    /* The automatic clock after a hand-started one is automatic. */
    start(0);
    screen_power_set(&p, SCREEN_CLOCK, now);
    touch();
    CHECK(after(MIN, AT(23, 0)) == SCREEN_CLOCK);
    CHECK(after(MIN, AT(7, 0)) == SCREEN_PAGES);
}

static void hold_ends(void)
{
    start(0);
    in.clock_on = false;
    in.focus = true;
    CHECK(after(30 * MIN, AT(12, 0)) == SCREEN_PAGES);
    in.focus = false;
    CHECK(after(1000, AT(12, 0)) == SCREEN_PAGES);   /* not dark the moment it ends */
    CHECK(after(5 * MIN, AT(12, 5)) == SCREEN_OFF);
}

static void clock_wraps(void)
{
    start(UINT32_MAX - 2 * MIN);
    in.clock_on = false;
    CHECK(after(MIN, AT(12, 0)) == SCREEN_PAGES);
    CHECK(after(3 * MIN, AT(12, 3)) == SCREEN_PAGES);   /* the counter has wrapped */
    CHECK(after(MIN, AT(12, 4)) == SCREEN_OFF);
    /* A start long ago is not taken for a recent one after the counter went round. */
    start(0);
    in.clock_on = false;
    in.sleep_s = 0;
    for (int i = 0; i < 12; i++) {
        CHECK(after(400'000'000u, AT(12, 0)) == SCREEN_PAGES);
    }
    in.sleep_s = 300;
    CHECK(after(1000, AT(12, 0)) == SCREEN_OFF);
}

int main(void)
{
    table();
    by_hand();
    whole_night();
    night_setting_off();
    slept_before_the_night();
    bedside_evening();
    clock_by_hand();
    hold_ends();
    clock_wraps();
    printf("%s\n", failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
