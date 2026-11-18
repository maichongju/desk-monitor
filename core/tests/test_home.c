#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "home.h"

static weather_rec_t rec(int code, int is_day)
{
    weather_rec_t w = {};
    w.code = (opt_i16_t){true, (int16_t)code};
    w.is_day = (opt_i16_t){true, (int16_t)is_day};
    return w;
}

int main(void)
{
    /* sky */
    weather_rec_t w = rec(0, 1);
    assert(home_sky(&w) == HOME_SKY_CLEAR);
    w = rec(3, 1);
    assert(home_sky(&w) == HOME_SKY_CLOUDY);
    w = rec(63, 1);
    assert(home_sky(&w) == HOME_SKY_RAIN);
    w = rec(73, 1);
    assert(home_sky(&w) == HOME_SKY_SNOW);
    w = rec(95, 0);
    assert(home_sky(&w) == HOME_SKY_STORM);
    weather_rec_t none = {};
    assert(home_sky(&none) == HOME_SKY_CLEAR);

    /* dark follows is_day; unknown is day */
    w = rec(0, 0);
    assert(home_is_dark(&w));
    w = rec(0, 1);
    assert(!home_is_dark(&w));
    assert(!home_is_dark(&none));

    /* feels-like: 3 degrees or more, in the unit shown */
    w = rec(0, 1);
    w.temp = (opt_i16_t){true, 180};
    w.feels = (opt_i16_t){true, 150};
    assert(home_show_feels(&w, false));
    w.feels.v = 160;   /* 2 degrees */
    assert(!home_show_feels(&w, false));
    w.feels.v = 210;   /* 3 degrees warmer */
    assert(home_show_feels(&w, false));
    w.feels.v = 190;   /* 1 C, but 2 F: still hidden */
    assert(!home_show_feels(&w, true));
    w.feels.valid = false;
    assert(!home_show_feels(&w, false));

    /* wind and rain thresholds */
    w.wind = (opt_i16_t){true, 24};
    assert(!home_show_wind(&w));
    w.wind.v = 25;
    assert(home_show_wind(&w));
    w.wind.valid = false;
    assert(!home_show_wind(&w));
    w.aqi = (opt_i16_t){true, 50};
    assert(!home_show_aqi(&w));
    w.aqi.v = 51;
    assert(home_show_aqi(&w));
    w.aqi.valid = false;
    assert(!home_show_aqi(&w));
    assert(!home_show_rain((opt_i16_t){true, 19}));
    assert(home_show_rain((opt_i16_t){true, 20}));
    assert(!home_show_rain((opt_i16_t){}));

    /* sun event */
    w = rec(0, 1);
    w.sunset = (opt_i16_t){true, 1032};
    w.next_sunrise = (opt_i16_t){true, 420};
    bool sunset = false;
    assert(home_sun_event(&w, &sunset).v == 1032 && sunset);
    w.is_day.v = 0;
    assert(home_sun_event(&w, &sunset).v == 420 && !sunset);

    /* PC line: an unlinked PC or a missing sample drops the item */
    sys_rec_t sys;
    telemetry_init(&sys);
    home_pc_t pc = home_pc(&sys, true);
    assert(!home_pc_any(&pc));
    opt_f32_set(&sys.cpu_usage, 23.4f);
    opt_f32_set(&sys.gpu_temp, 41.6f);
    opt_f32_set(&sys.net_rx, 12.0f);
    pc = home_pc(&sys, true);
    assert(pc.cpu && pc.cpu_pct == 23 && pc.gpu && pc.gpu_temp == 42 && !pc.net);
    opt_f32_set(&sys.net_tx, 2.0f);
    pc = home_pc(&sys, true);
    assert(pc.net);
    pc = home_pc(&sys, false);
    assert(!home_pc_any(&pc));

    /* the slot: Print only while a print is shown, and only with the printer linked */
    printer_rec_t pr;
    printer_rec_init(&pr);
    assert(!home_print_in_slot(&pr, true));   /* nothing heard yet */
    pr.state = PRINTER_IDLE;
    assert(!home_print_in_slot(&pr, true));
    const printer_state_t shown[] = {PRINTER_PREPARE, PRINTER_RUNNING, PRINTER_PAUSED, PRINTER_FINISHED};
    for (size_t i = 0; i < sizeof shown / sizeof shown[0]; i++) {
        pr.state = shown[i];
        assert(home_print_in_slot(&pr, true));
        assert(!home_print_in_slot(&pr, false));   /* the link is down: dropped, no offline text */
    }
    pr.state = PRINTER_FAILED;
    assert(!home_print_in_slot(&pr, true));
    assert(!home_print_in_slot(nullptr, true));

    /* what the slot shows by itself: Print first, Focus last */
    assert(home_slot_count(false) == 1 && home_slot_count(true) == 2);
    assert(home_slot_auto(true, false) == 0);    /* a print, Focus not running: Print */
    assert(home_slot_auto(true, true) == 1);     /* both running: Focus */
    assert(home_slot_auto(false, true) == 0);    /* Focus alone is the only item */
    assert(home_slot_auto(false, false) == 0);   /* nothing running: Focus ready */

    char b[8];
    home_fmt_rate(b, sizeof b, 0.44f);
    assert(!strcmp(b, "0.4"));
    home_fmt_rate(b, sizeof b, 2.4f);
    assert(!strcmp(b, "2.4"));
    home_fmt_rate(b, sizeof b, 12.0f);
    assert(!strcmp(b, "12"));
    home_fmt_rate(b, sizeof b, 134.6f);
    assert(!strcmp(b, "135"));
    home_fmt_rate(b, sizeof b, -1.0f);
    assert(!strcmp(b, "0.0"));

    printf("test_home: ok\n");
    return 0;
}
