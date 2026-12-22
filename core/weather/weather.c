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

opt_i16_t weather_code_with_precip(opt_i16_t code, opt_i16_t precip_tenths, opt_i16_t temp_tenths_c)
{
    if (!code.valid || !precip_tenths.valid || precip_tenths.v < 1) {
        return code;
    }
    bool dry = code.v <= 3 || code.v == 45 || code.v == 48;
    if (!dry) {
        return code;
    }
    int16_t wet = (temp_tenths_c.valid && temp_tenths_c.v <= 0) ? 71 : precip_tenths.v < 3 ? 51 : 61;
    return (opt_i16_t){.valid = true, .v = wet};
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

bool weather_is_wet(opt_i16_t code)
{
    switch (weather_glyph(code, (opt_i16_t){})) {
    case WEATHER_GLYPH_DRIZZLE:
    case WEATHER_GLYPH_RAIN:
    case WEATHER_GLYPH_STORM:
    case WEATHER_GLYPH_SNOW:
    case WEATHER_GLYPH_SLEET:
        return true;
    default:
        return false;
    }
}

bool weather_is_dark(const weather_rec_t *w, opt_i16_t now_minute)
{
    if (now_minute.valid && w->sunrise.valid && w->sunset.valid && w->sunrise.v < w->sunset.v) {
        return now_minute.v < w->sunrise.v || now_minute.v >= w->sunset.v;
    }
    return w->is_day.valid && w->is_day.v == 0;
}

bool weather_day_hours(const weather_rec_t *w, int day, int *first, int *count)
{
    int current = 0, last_minute = -1, from = -1, to = -1;
    for (int i = 0; i < WEATHER_HOURS; i++) {
        opt_i16_t m = w->hours[i].minute;
        if (!m.valid) {
            continue;   /* a gap inside a day stays part of it; missing hours at the end are left out */
        }
        if (m.v < last_minute) {   /* strictly less: an hour repeated by a clock change is the same day */
            current++;
        }
        last_minute = m.v;
        if (current == day) {
            from = from < 0 ? i : from;
            to = i;
        } else if (current > day) {
            break;
        }
    }
    if (from < 0) {
        return false;
    }
    *first = from;
    *count = to - from + 1;
    return true;
}

opt_i16_t weather_precip_stops(const weather_rec_t *w, opt_i16_t now_minute)
{
    constexpr int DAY_MIN = 24 * 60;
    opt_i16_t start = w->hours[0].minute;
    if (!weather_is_wet(w->code) || !start.valid) {
        return (opt_i16_t){};
    }
    /* hours[0] may already be dry while the current conditions say otherwise, so the search starts at the next. */
    for (int i = 1; i < 24 && i < WEATHER_HOURS; i++) {
        const weather_hour_t *h = &w->hours[i];
        if (!h->minute.valid || weather_glyph(h->code, h->is_day) == WEATHER_GLYPH_NONE) {
            break;
        }
        if (weather_is_wet(h->code)) {
            continue;
        }
        if (now_minute.valid) {
            int stop = (h->minute.v - start.v + DAY_MIN) % DAY_MIN;
            int now = (now_minute.v - start.v + DAY_MIN) % DAY_MIN;
            if (now < DAY_MIN / 2 && now >= stop) {   /* the record is older than the stop it names */
                break;
            }
        }
        return h->minute;
    }
    return (opt_i16_t){};
}

weather_uv_band_t weather_uv_band(int uv)
{
    return uv >= 8 ? WEATHER_UV_HIGH : uv >= 6 ? WEATHER_UV_MODERATE : WEATHER_UV_LOW;
}

weather_aqi_band_t weather_aqi_band(int aqi)
{
    return aqi >= 101 ? WEATHER_AQI_POOR : aqi >= 51 ? WEATHER_AQI_MODERATE : WEATHER_AQI_GOOD;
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
