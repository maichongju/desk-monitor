#include "weather/weather.h"

#include <math.h>

weather_glyph_t weather_glyph(opt_i16_t code, opt_i16_t is_day)
{
    if (!code.valid) {
        return WEATHER_GLYPH_NONE;
    }
    bool day = !is_day.valid || is_day.v != 0;
    switch (code.v) {
    case 0:
    case 1:
        return day ? WEATHER_GLYPH_CLEAR_DAY : WEATHER_GLYPH_CLEAR_NIGHT;
    case 2:
        return day ? WEATHER_GLYPH_PARTLY_DAY : WEATHER_GLYPH_PARTLY_NIGHT;
    case 3:
        return WEATHER_GLYPH_OVERCAST;
    case 45:
    case 48:
        return WEATHER_GLYPH_FOG;
    case 51:
    case 53:
    case 55:
        return WEATHER_GLYPH_DRIZZLE;
    case 56:
    case 57:
    case 66:
    case 67:
        return WEATHER_GLYPH_SLEET;
    case 61:
    case 63:
    case 65:
    case 80:
    case 81:
    case 82:
        return WEATHER_GLYPH_RAIN;
    case 71:
    case 73:
    case 75:
    case 77:
    case 85:
    case 86:
        return WEATHER_GLYPH_SNOW;
    case 95:
    case 96:
    case 99:
        return WEATHER_GLYPH_STORM;
    default:
        return WEATHER_GLYPH_NONE;
    }
}

const char *weather_condition(opt_i16_t code, opt_i16_t is_day)
{
    if (weather_glyph(code, is_day) == WEATHER_GLYPH_NONE) {
        return "--";
    }
    bool day = !is_day.valid || is_day.v != 0;
    switch (code.v) {
    case 0:  return day ? "Sunny" : "Clear night";
    case 1:  return day ? "Mostly sunny" : "Mostly clear";
    case 2:  return "Partly cloudy";
    case 3:  return "Overcast";
    case 45:
    case 48: return "Fog";
    case 51:
    case 53:
    case 55: return "Drizzle";
    case 56:
    case 57:
    case 66:
    case 67: return "Sleet";   /* "Freezing drizzle" would be cut at 152 px */
    case 61: return "Light rain";
    case 63: return "Rain";
    case 65: return "Heavy rain";
    case 80:
    case 81:
    case 82: return "Showers";
    case 71: return "Light snow";
    case 73: return "Snow";
    case 75: return "Heavy snow";
    case 77: return "Snow grains";
    case 85:
    case 86: return "Snow showers";
    default: return "Thunderstorm";   /* 95, 96, 99 */
    }
}

const char *weather_compass(int16_t degrees)
{
    static const char *const POINTS[16] = {"N", "NNE", "NE", "ENE", "E", "ESE", "SE", "SSE",
                                           "S", "SSW", "SW", "WSW", "W", "WNW", "NW", "NNW"};
    int d = degrees % 360;
    if (d < 0) {
        d += 360;
    }
    return POINTS[((d * 10 + 112) / 225) % 16];   /* 22.5 degrees per point, centred on it */
}

weather_uv_band_t weather_uv_band(int uv)
{
    return uv >= 8 ? WEATHER_UV_HIGH : uv >= 6 ? WEATHER_UV_MODERATE : WEATHER_UV_LOW;
}

bool weather_use_fahrenheit(const settings_t *s)
{
    return s->v.temp_unit == TEMP_F;
}

bool weather_use_mph(const settings_t *s)
{
    return s->v.wind_unit == WIND_MPH;
}

int weather_degrees(int16_t tenths_c, bool fahrenheit)
{
    double v = fahrenheit ? tenths_c * 0.18 + 32.0 : tenths_c / 10.0;
    return (int)lround(v);
}

int weather_speed(int16_t kmh, bool mph)
{
    return mph ? (int)lround(kmh * 0.621371) : kmh;
}
