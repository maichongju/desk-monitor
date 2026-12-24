#include "weather/openmeteo.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "base/json.h"

size_t openmeteo_url(char *buf, size_t cap, const place_t *place)
{
    int n = snprintf(buf, cap,
                     "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
                     "&timezone=auto&forecast_days=5&forecast_hours=%d"
                     "&current=temperature_2m,apparent_temperature,weather_code,is_day,"
                     "wind_speed_10m,wind_direction_10m,precipitation"
                     "&hourly=temperature_2m,weather_code,is_day,precipitation_probability,uv_index"
                     "&daily=weather_code,temperature_2m_max,temperature_2m_min,sunrise,sunset,"
                     "precipitation_probability_max,moonrise,moonset",
                     place->latitude, place->longitude, WEATHER_HOURS);
    return n > 0 && (size_t)n < cap ? (size_t)n : 0;
}

size_t openmeteo_air_url(char *buf, size_t cap, const place_t *place)
{
    int n = snprintf(buf, cap,
                     "https://air-quality-api.open-meteo.com/v1/air-quality?latitude=%.4f&longitude=%.4f"
                     "&timezone=auto&current=us_aqi",
                     place->latitude, place->longitude);
    return n > 0 && (size_t)n < cap ? (size_t)n : 0;
}

/* ---- field readers: every one leaves `out` invalid when the value is absent or out of range ---- */

static void read_scaled(json_t v, double scale, opt_i16_t *out)
{
    double d;
    if (json_num(v, &d)) {
        double r = round(d * scale);
        if (r >= INT16_MIN && r <= INT16_MAX) {
            *out = (opt_i16_t){.valid = true, .v = (int16_t)r};
        }
    }
}

static void read_tenths(json_t v, opt_i16_t *out)
{
    read_scaled(v, 10.0, out);
}

static void read_int(json_t v, opt_i16_t *out)
{
    read_scaled(v, 1.0, out);
}

/* "2026-11-02T14:15" -> 855. A date-only text gives no time. */
static void read_minute(json_t v, opt_i16_t *out)
{
    char s[24];
    if (!json_str(v, s, sizeof s) || strlen(s) < 16 || s[10] != 'T' || s[13] != ':') {
        return;
    }
    int h = (s[11] - '0') * 10 + (s[12] - '0');
    int m = (s[14] - '0') * 10 + (s[15] - '0');
    if (h >= 0 && h < 24 && m >= 0 && m < 60) {
        *out = (opt_i16_t){.valid = true, .v = (int16_t)(h * 60 + m)};
    }
}

/* 0 Sunday .. 6 Saturday from "YYYY-MM-DD". */
static void read_weekday(json_t v, opt_i16_t *out)
{
    char s[16];
    int y, m, d;
    if (!json_str(v, s, sizeof s) || sscanf(s, "%4d-%2d-%2d", &y, &m, &d) != 3 || m < 1 || m > 12 ||
        d < 1 || d > 31) {
        return;
    }
    /* days since 1970-01-01 (Thursday), civil calendar */
    y -= m <= 2;
    int era = (y >= 0 ? y : y - 399) / 400;
    int yoe = y - era * 400;
    int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    int days = era * 146097 + doe - 719468;
    *out = (opt_i16_t){.valid = true, .v = (int16_t)(((days % 7) + 7 + 4) % 7)};
}

/* Index of the first string in `times` that starts with `prefix`, or -1. */
static int find_prefix(json_t times, const char *prefix)
{
    size_t plen = strlen(prefix);
    for (size_t i = 0;; i++) {
        json_t t = json_at(times, i);
        if (t.p == nullptr) {
            return -1;
        }
        if (t.n >= plen + 1 && memcmp(t.p + 1, prefix, plen) == 0) {
            return (int)i;
        }
    }
}

static json_t col(json_t section, const char *name, int index)
{
    return index < 0 ? (json_t){} : json_at(json_get(section, name), (size_t)index);
}

static void parse_hours(json_t hourly, const char *hour_prefix, weather_rec_t *out)
{
    /* Each column is looked up once: json_get reads past every column before the one asked for. */
    json_t time = json_get(hourly, "time");
    int first = find_prefix(time, hour_prefix);
    if (first < 0) {
        return;
    }
    json_t code = json_get(hourly, "weather_code"), is_day = json_get(hourly, "is_day");
    json_t temp = json_get(hourly, "temperature_2m"), rain = json_get(hourly, "precipitation_probability");
    for (int k = 0; k < WEATHER_HOURS; k++) {
        size_t i = (size_t)(first + k);
        weather_hour_t *h = &out->hours[k];
        read_minute(json_at(time, i), &h->minute);
        read_int(json_at(code, i), &h->code);
        read_int(json_at(is_day, i), &h->is_day);
        read_tenths(json_at(temp, i), &h->temp);
        read_int(json_at(rain, i), &h->rain);
    }
    out->rain = out->hours[0].rain;
    read_int(col(hourly, "uv_index", first), &out->uv);
}

static void parse_days(json_t daily, const char *date_prefix, weather_rec_t *out)
{
    int today = find_prefix(json_get(daily, "time"), date_prefix);
    if (today < 0) {
        return;
    }
    read_tenths(col(daily, "temperature_2m_max", today), &out->high);
    read_tenths(col(daily, "temperature_2m_min", today), &out->low);
    read_minute(col(daily, "sunrise", today), &out->sunrise);
    read_minute(col(daily, "sunset", today), &out->sunset);
    read_minute(col(daily, "moonrise", today), &out->moonrise);
    read_minute(col(daily, "moonset", today), &out->moonset);
    for (int k = 0; k < WEATHER_DAYS; k++) {
        int i = today + 1 + k;
        weather_day_t *d = &out->days[k];
        read_weekday(col(daily, "time", i), &d->weekday);
        read_int(col(daily, "weather_code", i), &d->code);
        read_tenths(col(daily, "temperature_2m_max", i), &d->high);
        read_tenths(col(daily, "temperature_2m_min", i), &d->low);
        read_int(col(daily, "precipitation_probability_max", i), &d->rain);
    }
}

openmeteo_status_t openmeteo_parse_air(const char *text, size_t len, opt_i16_t *aqi)
{
    *aqi = (opt_i16_t){};
    json_t root = json_parse(text, len);
    if (root.p == nullptr || root.p[0] != '{') {
        return OPENMETEO_BAD_JSON;
    }
    json_t error = json_get(root, "error");
    if (error.n == 4 && memcmp(error.p, "true", 4) == 0) {
        return OPENMETEO_API_ERROR;
    }
    json_t current = json_get(root, "current");
    if (current.p == nullptr) {
        return OPENMETEO_NO_DATA;
    }
    opt_i16_t v = {};
    read_int(json_get(current, "us_aqi"), &v);
    if (v.valid && v.v >= 0 && v.v <= 500) {
        *aqi = v;
    }
    return OPENMETEO_OK;
}

openmeteo_status_t openmeteo_parse(const char *text, size_t len, weather_rec_t *out)
{
    memset(out, 0, sizeof *out);
    json_t root = json_parse(text, len);
    if (root.p == nullptr || root.p[0] != '{') {
        return OPENMETEO_BAD_JSON;
    }
    json_t error = json_get(root, "error");
    if (error.n == 4 && memcmp(error.p, "true", 4) == 0) {
        return OPENMETEO_API_ERROR;
    }
    json_t current = json_get(root, "current");
    if (current.p == nullptr) {
        return OPENMETEO_NO_DATA;
    }
    if (!json_str(json_get(root, "timezone"), out->zone, sizeof out->zone)) {
        out->zone[0] = '\0';
    }
    read_tenths(json_get(current, "temperature_2m"), &out->temp);
    read_tenths(json_get(current, "apparent_temperature"), &out->feels);
    read_int(json_get(current, "weather_code"), &out->code);
    opt_i16_t precip = {};
    read_tenths(json_get(current, "precipitation"), &precip);
    out->code = weather_code_with_precip(out->code, precip, out->temp);
    read_int(json_get(current, "is_day"), &out->is_day);
    read_int(json_get(current, "wind_speed_10m"), &out->wind);
    read_int(json_get(current, "wind_direction_10m"), &out->wind_from);

    /* "2026-11-02T14:15": the first 13 characters name the hour, the first 10 the day. */
    char now[24];
    if (json_str(json_get(current, "time"), now, sizeof now) && strlen(now) >= 16) {
        opt_i16_t now_min = {};
        read_minute(json_get(current, "time"), &now_min);
        char hour_prefix[14], date_prefix[11];
        memcpy(hour_prefix, now, 13);
        hour_prefix[13] = '\0';
        memcpy(date_prefix, now, 10);
        date_prefix[10] = '\0';
        parse_hours(json_get(root, "hourly"), hour_prefix, out);
        json_t daily = json_get(root, "daily");
        parse_days(daily, date_prefix, out);

        if (now_min.valid && out->sunrise.valid) {
            if (now_min.v < out->sunrise.v) {
                out->next_sunrise = out->sunrise;
            } else {
                int today = find_prefix(json_get(daily, "time"), date_prefix);
                read_minute(col(daily, "sunrise", today + 1), &out->next_sunrise);
            }
        }
    }
    return OPENMETEO_OK;
}
