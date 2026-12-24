#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "focus.h"

int main(void)
{
    /* "Time is up" stays until a tap or a new countdown. */
    focus_t d;
    focus_init(&d, 5);
    focus_toggle(&d, 0);
    assert(!d.done && focus_tick(&d, 5 * 60'000) && d.done && d.state == FOCUS_IDLE);
    assert(!focus_tick(&d, 6 * 60'000) && d.done);
    focus_dismiss(&d);
    assert(!d.done);
    focus_toggle(&d, 0);
    (void)focus_tick(&d, 5 * 60'000);
    focus_toggle(&d, 6 * 60'000);
    assert(!d.done && d.state == FOCUS_RUNNING);
    focus_toggle(&d, 11 * 60'000);   /* a pause that comes too late: the countdown has ended */
    assert(d.done && d.state == FOCUS_IDLE);

    /* stop: ready again at the same length, running or paused, and never "Time is up" */
    focus_init(&d, 45);
    focus_toggle(&d, 0);
    assert(!focus_tick(&d, 60'000));
    focus_stop(&d);
    assert(d.state == FOCUS_IDLE && !d.done && focus_seconds(&d) == 45 * 60);
    assert(!focus_tick(&d, 90 * 60'000) && !d.done);
    focus_toggle(&d, 0);
    focus_toggle(&d, 1000);
    focus_stop(&d);
    assert(d.state == FOCUS_IDLE && !d.done && focus_seconds(&d) == 45 * 60);

    /* when it ends: steady although the clock has no seconds, right again after a pause or a changed clock */
    focus_init(&d, 25);
    focus_track_end(&d, 600);
    assert(d.end_minute == -1);
    focus_toggle(&d, 0);
    focus_track_end(&d, 600);   /* 10:00 and some seconds */
    assert(d.end_minute == 625 && focus_minutes_left(&d) == 25);
    for (int s = 1; s < 24 * 60; s++) {
        assert(!focus_tick(&d, (uint32_t)s * 1000));
        focus_track_end(&d, 600 + (s + 40) / 60);
        assert(d.end_minute == 625);
    }
    assert(focus_minutes_left(&d) == 2);
    focus_track_end(&d, 700);
    assert(d.end_minute == 702);
    focus_toggle(&d, 24 * 60'000);
    focus_track_end(&d, 700);
    assert(d.state == FOCUS_PAUSED && d.end_minute == -1 && focus_minutes_left(&d) == 1);
    focus_init(&d, 45);
    focus_toggle(&d, 0);
    focus_track_end(&d, 23 * 60 + 30);   /* past midnight */
    assert(d.end_minute == 15);
    focus_track_end(&d, -1);
    assert(d.end_minute == -1);

    focus_t f;
    focus_init(&f, 25);
    assert(f.state == FOCUS_IDLE && focus_seconds(&f) == 25 * 60 && !focus_running(&f));

    /* the length is clamped, and the presets are the four of the mockup */
    focus_init(&f, 1);
    assert(f.minutes == FOCUS_MIN_MINUTES);
    focus_init(&f, 999);
    assert(f.minutes == FOCUS_MAX_MINUTES);
    assert(focus_preset(0) == 15 && focus_preset(1) == 25 && focus_preset(2) == 45 && focus_preset(3) == 60);
    assert(focus_preset(-1) == 0 && focus_preset(FOCUS_PRESET_COUNT) == 0);

    /* start, count down, pause, resume */
    focus_init(&f, 25);
    focus_toggle(&f, 1000);
    assert(focus_running(&f) && focus_seconds(&f) == 25 * 60);
    assert(!focus_tick(&f, 1000 + 18'000));
    assert(focus_seconds(&f) == 25 * 60 - 18);
    focus_toggle(&f, 1000 + 18'500);   /* pause: the half second already passed counts */
    assert(f.state == FOCUS_PAUSED);
    int paused_at = focus_seconds(&f);
    assert(!focus_tick(&f, 1000 + 99'000));   /* time does not run while paused */
    assert(focus_seconds(&f) == paused_at);
    focus_toggle(&f, 200'000);
    assert(focus_running(&f));
    assert(!focus_tick(&f, 200'000 + 1000));
    assert(focus_seconds(&f) == paused_at - 1);

    /* the length changes only while ready */
    focus_set_minutes(&f, 45);
    assert(f.minutes == 25);
    focus_init(&f, 25);
    focus_set_minutes(&f, 45);
    assert(f.minutes == 45 && focus_seconds(&f) == 45 * 60);

    /* reaching zero returns to ready at the chosen length, and says so once */
    focus_init(&f, 15);
    focus_toggle(&f, 5000);
    assert(!focus_tick(&f, 5000 + 15 * 60'000 - 1));
    assert(focus_seconds(&f) == 1);
    assert(focus_tick(&f, 5000 + 15 * 60'000));
    assert(f.state == FOCUS_IDLE && focus_seconds(&f) == 15 * 60);
    assert(!focus_tick(&f, 5000 + 16 * 60'000));

    /* the millisecond clock wraps */
    focus_init(&f, 15);
    focus_toggle(&f, 0xFFFFFF00u);
    assert(!focus_tick(&f, 0x00000400u));   /* 0x500 ms later */
    assert(focus_seconds(&f) == 15 * 60 - 1);

    /* text */
    char b[8];
    focus_fmt(b, sizeof b, 25 * 60);
    assert(strcmp(b, "25:00") == 0);
    focus_fmt(b, sizeof b, 18 * 60 + 42);
    assert(strcmp(b, "18:42") == 0);
    focus_fmt(b, sizeof b, 60 * 60);
    assert(strcmp(b, "60:00") == 0);
    focus_fmt(b, sizeof b, -3);
    assert(strcmp(b, "00:00") == 0);

    puts("test_focus ok");
    return 0;
}
