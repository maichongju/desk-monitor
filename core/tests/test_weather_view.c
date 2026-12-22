#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "weather/weather_view.h"

constexpr opt_i16_t NIL = {};

static opt_i16_t v(int x)
{
    return (opt_i16_t){.valid = true, .v = (int16_t)x};
}

static weather_rec_t w;
static weather_chart_t c;
static char buf[64];

/* Five days from `hour`:00, dry, 5 degrees, no chance of rain. */
static void start(int hour)
{
    w = (weather_rec_t){.code = v(3), .is_day = v(1), .high = v(80), .low = v(-10)};
    for (int i = 0; i < WEATHER_HOURS; i++) {
        int h = (hour + i) % 24;
        w.hours[i] = (weather_hour_t){.minute = v(h * 60), .code = v(3), .is_day = v(h >= 7 && h < 17), .temp = v(50), .rain = v(0)};
    }
    for (int i = 0; i < WEATHER_DAYS; i++) {
        w.days[i] = (weather_day_t){.weekday = v(i), .code = v(3), .high = v(10 * i), .low = v(-20), .rain = v(19 + i)};
    }
}

static void wet(int from, int to, int code, int chance)
{
    for (int i = from; i < to; i++) {
        w.hours[i].code = v(code);
        w.hours[i].rain = v(chance);
    }
}

static const char *line(int day, bool use24)
{
    weather_chart(&w, day, NIL, &c);
    weather_rain_line(buf, sizeof buf, &w, &c, use24);
    return buf;
}

static bool says(const char *want)
{
    if (strcmp(buf, want) != 0) {
        printf("got \"%s\", want \"%s\"\n", buf, want);
        return false;
    }
    return true;
}

static void check_chart(void)
{
    start(17);
    weather_chart(&w, 0, NIL, &c);
    assert(c.from_now && c.first == 0 && c.count == 24 && c.peak == -1);
    assert(c.minute[0] == 17 * 60 && c.temp[0] == 5.0f && c.glyph[0] == WEATHER_GLYPH_OVERCAST);
    assert(c.night[0] && c.night[13] && !c.night[14]);   /* 17:00 and 06:00, 07:00 */

    /* A whole day starts at its own midnight; the last day is whole too, whatever the hour is now. */
    weather_chart(&w, 1, NIL, &c);
    assert(!c.from_now && c.first == 7 && c.count == 24 && c.minute[0] == 0 && c.minute[23] == 23 * 60);
    for (int hour = 0; hour < 24; hour++) {
        start(hour);
        weather_chart(&w, WEATHER_DAYS, NIL, &c);
        assert(c.count == 24 && c.minute[0] == 0);
    }
    weather_chart(&w, WEATHER_DAYS + 1, NIL, &c);   /* past the end: at most a rest, never outside the record */
    assert(c.first + c.count <= WEATHER_HOURS);

    /* The chart starts at the current hour, not at the hour the record was made. */
    start(23);
    weather_chart(&w, 0, v(23 * 60 + 59), &c);
    assert(c.first == 0);
    weather_chart(&w, 0, v(2 * 60 + 5), &c);
    assert(c.first == 3 && c.minute[0] == 2 * 60 && c.count == 24);
    weather_chart(&w, 0, v(22 * 60 + 58), &c);   /* the clock is a little behind */
    assert(c.first == 0);

    /* Missing values and chances outside the scale. */
    start(8);
    w.hours[2] = (weather_hour_t){};
    w.hours[3].rain = v(4);
    w.hours[4].rain = v(5);
    w.hours[5].rain = v(130);
    weather_chart(&w, 0, NIL, &c);
    assert(isnan(c.temp[2]) && c.minute[2] == -1 && c.glyph[2] == WEATHER_GLYPH_NONE && !c.night[2]);
    assert(c.rain[3] == 0 && c.rain[4] == 5 && c.rain[5] == 100 && c.peak == 5);
    start(17);
    wet(2, 20, 3, 19);
    weather_chart(&w, 0, NIL, &c);
    assert(c.rain[2] == 0 && c.peak == -1);

    static weather_rec_t none;
    weather_chart(&none, 0, NIL, &c);
    assert(isnan(c.temp[0]) && c.peak == -1);
    weather_chart(&none, 2, NIL, &c);
    assert(c.count == 0);

    /* Equal charts compare as equal. */
    static weather_chart_t a, b;
    memset(&b, 0xFF, sizeof b);
    weather_chart(&w, 1, NIL, &a);
    weather_chart(&w, 1, NIL, &b);
    assert(memcmp(&a, &b, sizeof a) == 0);
}

static void check_line(void)
{
    start(17);
    line(0, true);
    assert(says("No rain expected"));
    wet(0, 5, 73, 90);
    line(0, true);
    assert(says("Snow likely until 22:00"));
    line(0, false);
    assert(says("Snow likely until 10 PM"));
    line(1, true);
    assert(says("No rain expected"));   /* another day */

    start(0);
    wet(24 + 14, 24 + 22, 71, 60);
    line(1, true);
    assert(says("Snow likely 14:00 to 22:00"));
    line(1, false);
    assert(says("Snow likely 2 PM to 10 PM"));
    wet(24 + 22, 24 + 24, 71, 50);
    line(1, true);
    assert(says("Snow likely from 14:00"));
    wet(24, 48, 67, 100);
    line(1, true);
    assert(says("Freezing rain likely all day"));

    start(9);
    wet(3, 5, 61, 49);
    line(0, true);
    assert(says("Rain possible"));   /* a number stands in the chart, so "none expected" would be wrong */
    wet(3, 5, 61, 19);
    line(0, true);
    assert(says("No rain expected"));
    wet(3, 6, 61, 80);
    wet(6, 7, 95, 80);
    wet(10, 20, 95, 80);
    line(0, true);
    assert(says("Rain likely 12:00 to 16:00"));   /* the first stretch, by what most of it has */
    w.hours[7].minute = NIL;
    line(0, true);
    assert(says("Rain likely 12:00 to 16:00"));

    start(9);
    wet(1, 3, 61, 70);
    wet(3, 5, 75, 70);
    line(0, true);
    assert(says("Snow likely 10:00 to 14:00"));   /* half and half: the worse one */
    wet(1, 5, 3, 70);
    line(0, true);
    assert(says("Rain likely 10:00 to 14:00"));   /* a dry sky with a high chance */
    for (int i = 0; i < 24; i++) {
        w.hours[i].temp = v(-30);
    }
    line(0, true);
    assert(says("Snow likely 10:00 to 14:00"));
    wet(1, 5, 3, 0);
    line(0, true);
    assert(says("No snow expected"));

    for (int i = 0; i < 24; i++) {
        w.hours[i].rain = NIL;
    }
    line(0, true);
    assert(says(""));
    static weather_rec_t none;
    w = none;
    line(3, true);
    assert(says(""));
}

static void check_days(void)
{
    start(17);
    wet(1, 3, 73, 60);
    wet(9, 12, 95, 90);   /* tomorrow */
    weather_day_t d = weather_day_tile(&w, 0, NIL);
    assert(!d.weekday.valid && d.code.v == 73 && d.rain.v == 60 && d.high.v == 80 && d.low.v == -10);
    d = weather_day_tile(&w, 0, v(20 * 60 + 1));   /* the snow is over */
    assert(d.code.v == 3 && !d.rain.valid);
    d = weather_day_tile(&w, 0, v(60));   /* the record's day is over: what it said of now is left */
    assert(d.code.v == 3 && !d.rain.valid);
    w.code = v(123);
    assert(weather_day_tile(&w, 0, NIL).code.v == 73);   /* an unknown code never wins */
    assert(!weather_day_tile(&w, 1, NIL).rain.valid && weather_day_tile(&w, 2, NIL).rain.v == 20);
    assert(weather_day_tile(&w, 4, NIL).weekday.v == 3 && !weather_day_tile(&w, 5, NIL).high.valid);
}

static void check_sun(void)
{
    w = (weather_rec_t){.sunrise = v(468), .sunset = v(1002), .next_sunrise = v(469)};
    weather_sun_t s = weather_sun(&w, v(467));
    assert(s.state == WEATHER_SUN_RISES_TODAY && s.minute.v == 468);
    s = weather_sun(&w, v(735));
    assert(s.state == WEATHER_SUN_SETS && s.minute.v == 1002 && s.rose.v == 468 && s.share == 0.5f);
    s = weather_sun(&w, v(1002));
    assert(s.state == WEATHER_SUN_RISES_TOMORROW && s.minute.v == 469);
    assert(weather_sun(&w, NIL).state == WEATHER_SUN_UNKNOWN);
    w.hours[0].minute = v(600);
    assert(weather_sun(&w, NIL).state == WEATHER_SUN_SETS);
    w.sunrise = w.sunset = v(0);   /* a summer without nights */
    assert(weather_sun(&w, v(600)).state == WEATHER_SUN_UNKNOWN);
}

static void check_words(void)
{
    weather_degrees_text(buf, sizeof buf, v(-184), false);
    assert(says("-18\xC2\xB0"));
    weather_degrees_text(buf, sizeof buf, v(400), true);
    assert(says("104\xC2\xB0"));
    weather_degrees_text(buf, sizeof buf, NIL, true);
    assert(says("--"));
    weather_time_text(buf, sizeof buf, 9 * 60, true);
    assert(says("09:00"));
    weather_time_text(buf, sizeof buf, 0, false);
    assert(says("12 AM"));
    weather_time_text(buf, sizeof buf, 13 * 60 + 30, false);   /* a place half an hour off */
    assert(says("1:30 PM"));
    weather_time_text(buf, sizeof buf, -1, false);
    assert(says("--:--"));
}

static void check_state(void)
{
    assert(weather_view_state(true, REC_FRESH, true, 0) == WEATHER_VIEW_READY);
    assert(weather_view_state(true, REC_STALE, false, 0) == WEATHER_VIEW_OLD);
    assert(weather_view_state(true, REC_OFFLINE, false, 0) == WEATHER_VIEW_OLD);
    assert(weather_view_state(false, REC_OFFLINE, false, 19'999) == WEATHER_VIEW_LOADING);
    assert(weather_view_state(false, REC_OFFLINE, false, 20'000) == WEATHER_VIEW_NO_ANSWER);
    assert(weather_view_state(false, REC_OFFLINE, true, 0) == WEATHER_VIEW_NO_WIFI);
}

int main(void)
{
    check_state();
    check_chart();
    check_line();
    check_days();
    check_sun();
    check_words();
    printf("test_weather_view: ok\n");
    return 0;
}
