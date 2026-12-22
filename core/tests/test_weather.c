#include <assert.h>
#include <string.h>

#include "hal_sim.h"
#include "weather/weather.h"

static opt_i16_t v(int x)
{
    return (opt_i16_t){.valid = true, .v = (int16_t)x};
}


/* `wet` hours of snow from 20:00, then overcast. */
static weather_rec_t falling(int wet)
{
    static weather_rec_t w;
    w = (weather_rec_t){.code = v(73)};
    for (int i = 0; i < WEATHER_HOURS; i++) {
        w.hours[i] = (weather_hour_t){.minute = v((20 + i) % 24 * 60), .code = v(i < wet ? 73 : 3)};
    }
    return w;
}

static void check_precip_stops(void)
{
    const opt_i16_t unknown = {};
    assert(weather_is_wet(v(51)) && weather_is_wet(v(95)) && !weather_is_wet(v(45)) && !weather_is_wet(unknown));

    weather_rec_t w = falling(2);
    opt_i16_t stop = weather_precip_stops(&w, unknown);
    assert(stop.valid && stop.v == 22 * 60);
    assert(weather_precip_stops(&w, v(21 * 60 + 59)).valid);
    assert(weather_precip_stops(&w, v(19 * 60 + 58)).valid);    /* the clock a little behind the record */
    assert(!weather_precip_stops(&w, v(22 * 60)).valid);        /* the record is older than its own stop */

    w = falling(6);
    assert(weather_precip_stops(&w, v(20 * 60)).v == 2 * 60);   /* past midnight */

    w = falling(0);   /* rain seen now, but the hourly codes are dry */
    assert(weather_precip_stops(&w, unknown).v == 21 * 60);

    w = falling(3);
    w.hours[1].code = v(61);   /* snow turning into rain has not stopped */
    assert(weather_precip_stops(&w, unknown).v == 23 * 60);
    w.hours[1].code = unknown;
    assert(!weather_precip_stops(&w, unknown).valid);

    w = falling(2);
    w.code = v(3);
    assert(!weather_precip_stops(&w, unknown).valid);   /* nothing falls now */
    w = falling(30);
    assert(!weather_precip_stops(&w, unknown).valid);   /* goes on for a day or more */

    int first = 0, count = 0;
    w = falling(2);
    assert(weather_day_hours(&w, 0, &first, &count) && first == 0 && count == 4);
    w.hours[2].minute = unknown;   /* a gap inside a day */
    assert(weather_day_hours(&w, 0, &first, &count) && first == 0 && count == 4);
    static weather_rec_t none;
    assert(!weather_day_hours(&none, 0, &first, &count));
}

int main(void)
{
    check_precip_stops();
    constexpr opt_i16_t NIL = {};

    /* night by today's sun, and by the record's own word when that is missing */
    static weather_rec_t sky;
    sky = (weather_rec_t){.is_day = v(1), .sunrise = v(468), .sunset = v(1002)};
    assert(weather_is_dark(&sky, v(467)) && !weather_is_dark(&sky, v(468)) && !weather_is_dark(&sky, v(1001)));
    assert(weather_is_dark(&sky, v(1002)) && !weather_is_dark(&sky, NIL));
    sky.sunset = NIL;
    assert(!weather_is_dark(&sky, v(1300)));
    sky.is_day = v(0);
    assert(weather_is_dark(&sky, v(700)));
    sky.is_day = NIL;
    assert(!weather_is_dark(&sky, v(700)));

    /* every glyph in design.md's table, by WMO code */
    assert(weather_glyph(v(0), v(1)) == WEATHER_GLYPH_CLEAR_DAY);
    assert(weather_glyph(v(1), v(1)) == WEATHER_GLYPH_CLEAR_DAY);
    assert(weather_glyph(v(0), v(0)) == WEATHER_GLYPH_CLEAR_NIGHT);
    assert(weather_glyph(v(2), v(1)) == WEATHER_GLYPH_PARTLY_DAY);
    assert(weather_glyph(v(2), v(0)) == WEATHER_GLYPH_PARTLY_NIGHT);
    assert(weather_glyph(v(3), v(0)) == WEATHER_GLYPH_OVERCAST);
    assert(weather_glyph(v(45), v(1)) == WEATHER_GLYPH_FOG && weather_glyph(v(48), v(1)) == WEATHER_GLYPH_FOG);
    assert(weather_glyph(v(53), v(1)) == WEATHER_GLYPH_DRIZZLE);
    assert(weather_glyph(v(63), v(1)) == WEATHER_GLYPH_RAIN && weather_glyph(v(81), v(1)) == WEATHER_GLYPH_RAIN);
    assert(weather_glyph(v(95), v(1)) == WEATHER_GLYPH_STORM && weather_glyph(v(99), v(1)) == WEATHER_GLYPH_STORM);
    assert(weather_glyph(v(73), v(1)) == WEATHER_GLYPH_SNOW && weather_glyph(v(86), v(1)) == WEATHER_GLYPH_SNOW);
    assert(weather_glyph(v(56), v(1)) == WEATHER_GLYPH_SLEET && weather_glyph(v(67), v(1)) == WEATHER_GLYPH_SLEET);

    /* unknown code or no code: no glyph and a dash, never a wrong one; unknown day flag counts as day */
    assert(weather_glyph(v(4), v(1)) == WEATHER_GLYPH_NONE);
    assert(weather_glyph(NIL, v(1)) == WEATHER_GLYPH_NONE);
    assert(strcmp(weather_condition(v(4), v(1)), "--") == 0);
    assert(weather_glyph(v(0), NIL) == WEATHER_GLYPH_CLEAR_DAY);

    assert(strcmp(weather_condition(v(0), v(1)), "Sunny") == 0);
    assert(strcmp(weather_condition(v(0), v(0)), "Clear night") == 0);
    assert(strcmp(weather_condition(v(57), v(1)), "Freezing drizzle") == 0 && strcmp(weather_condition(v(66), v(1)), "Freezing rain") == 0);
    assert(strcmp(weather_condition(v(95), v(1)), "Thunderstorm") == 0);
    for (int code = 0; code < 100; code++) {   /* every known code has a word */
        if (weather_glyph(v(code), v(1)) != WEATHER_GLYPH_NONE) {
            assert(weather_condition(v(code), v(1))[0] != '-');
        }
    }

    assert(strcmp(weather_compass(0), "N") == 0);
    assert(strcmp(weather_compass(11), "N") == 0 && strcmp(weather_compass(12), "NNE") == 0);
    assert(strcmp(weather_compass(90), "E") == 0);
    assert(strcmp(weather_compass(209), "SSW") == 0);
    assert(strcmp(weather_compass(337), "NNW") == 0 && strcmp(weather_compass(349), "N") == 0);
    assert(strcmp(weather_compass(-90), "W") == 0 && strcmp(weather_compass(450), "E") == 0);

    assert(weather_uv_band(0) == WEATHER_UV_LOW && weather_uv_band(3) == WEATHER_UV_LOW && weather_uv_band(5) == WEATHER_UV_LOW);
    assert(weather_uv_band(6) == WEATHER_UV_MODERATE && weather_uv_band(7) == WEATHER_UV_MODERATE);
    assert(weather_uv_band(8) == WEATHER_UV_HIGH && weather_uv_band(11) == WEATHER_UV_HIGH);
    assert(weather_aqi_band(0) == WEATHER_AQI_GOOD && weather_aqi_band(50) == WEATHER_AQI_GOOD);
    assert(weather_aqi_band(51) == WEATHER_AQI_MODERATE && weather_aqi_band(100) == WEATHER_AQI_MODERATE);
    assert(weather_aqi_band(101) == WEATHER_AQI_POOR && weather_aqi_band(500) == WEATHER_AQI_POOR);

    /* units: stored as tenths of C and km/h, rounded half away from zero when shown */
    assert(weather_degrees(145, false) == 15 && weather_degrees(-145, false) == -15);
    assert(weather_degrees(-274, false) == -27 && weather_degrees(0, false) == 0);
    assert(weather_degrees(0, true) == 32 && weather_degrees(1000, true) == 212);
    assert(weather_degrees(400, true) == 104);   /* 40.0 C, the worst case in the mockup */
    assert(weather_degrees(-274, true) == -17);
    assert(weather_speed(32, false) == 32 && weather_speed(32, true) == 20 && weather_speed(25, true) == 16);

    /* Auto means Celsius and km/h until the location is known */
    hal_sim_kv_t kv;
    settings_t s;
    hal_sim_kv_open(&kv, nullptr);
    settings_init(&s, &kv.kv);
    assert(!weather_use_fahrenheit(&s) && !weather_use_mph(&s));
    assert(settings_set(&s, "u.temp", TEMP_F, 0) == SET_OK && weather_use_fahrenheit(&s));
    assert(settings_set(&s, "u.wind", WIND_MPH, 0) == SET_OK && weather_use_mph(&s));
    return 0;
}
