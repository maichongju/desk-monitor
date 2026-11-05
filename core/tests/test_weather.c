#include <assert.h>
#include <string.h>

#include "hal_sim.h"
#include "weather/weather.h"

static opt_i16_t v(int x)
{
    return (opt_i16_t){.valid = true, .v = (int16_t)x};
}

int main(void)
{
    constexpr opt_i16_t NIL = {};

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
    assert(strcmp(weather_condition(v(57), v(1)), "Sleet") == 0);   /* never "Freezing drizzle" */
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
