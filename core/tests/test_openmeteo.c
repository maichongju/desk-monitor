#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "weather/openmeteo.h"

/* A reply as Open-Meteo sends it (Toronto, 2026-11-02 13:30 local, trimmed to what the URL asks for),
 * with a moonset of null as happens on some days. */
#define REPLY_HEAD \
    "{\"latitude\":43.70455,\"longitude\":-79.404625,\"utc_offset_seconds\":-18000,\"timezone\":\"America/Toronto\"," \
    "\"current_units\":{\"time\":\"iso8601\",\"temperature_2m\":\"\xC2\xB0\x43\"}," \
    "\"current\":{\"time\":\"%s\",\"interval\":900,\"temperature_2m\":18.0,\"apparent_temperature\":15.8," \
    "\"weather_code\":3,\"is_day\":%d,\"wind_speed_10m\":12.1,\"wind_direction_10m\":209},"

#define REPLY_TAIL \
    "\"hourly\":{\"time\":[\"2026-11-02T13:00\",\"2026-11-02T14:00\",\"2026-11-02T15:00\",\"2026-11-02T16:00\"," \
    "\"2026-11-02T17:00\",\"2026-11-02T18:00\"],\"temperature_2m\":[17.7,17.6,18.1,17.9,15.6,-14.6]," \
    "\"weather_code\":[0,0,61,61,3,95],\"is_day\":[1,1,1,1,1,0]," \
    "\"precipitation_probability\":[1,1,70,60,10,null],\"uv_index\":[3.05,1.55,1.70,0.95,0.20,0.00]}," \
    "\"daily\":{\"time\":[\"2026-11-02\",\"2026-11-03\",\"2026-11-04\",\"2026-11-05\",\"2026-11-06\"]," \
    "\"weather_code\":[3,51,61,53,51],\"temperature_2m_max\":[18.1,18.7,20.7,18.2,13.6]," \
    "\"temperature_2m_min\":[7.1,12.2,12.3,13.6,5.9]," \
    "\"sunrise\":[\"2026-11-02T06:54\",\"2026-11-03T06:56\",\"2026-11-04T06:57\",\"2026-11-05T06:58\",\"2026-11-06T07:00\"]," \
    "\"sunset\":[\"2026-11-02T17:06\",\"2026-11-03T17:05\",\"2026-11-04T17:04\",\"2026-11-05T17:03\",\"2026-11-06T17:01\"]," \
    "\"precipitation_probability_max\":[3,13,80,81,null]," \
    "\"moonrise\":[\"2026-11-02T00:12\",\"2026-11-03T00:44\",null,null,null]," \
    "\"moonset\":[null,\"2026-11-03T14:30\",null,null,null]}}"

static char reply[OPENMETEO_REPLY_MAX];

static size_t make(const char *now, int is_day)
{
    int n = snprintf(reply, sizeof reply, REPLY_HEAD, now, is_day);
    n += snprintf(reply + n, sizeof reply - (size_t)n, "%s", REPLY_TAIL);
    return (size_t)n;
}

static void check_url(void)
{
    char url[OPENMETEO_URL_MAX];
    size_t n = openmeteo_url(url, sizeof url, &PLACE_DEFAULT);
    assert(n == strlen(url) && n > 0);
    assert(strncmp(url, "https://api.open-meteo.com/v1/forecast?", 38) == 0);
    assert(strstr(url, "latitude=43.7001&longitude=-79.4163"));
    assert(strstr(url, "timezone=auto") && strstr(url, "forecast_days=5") && strstr(url, "forecast_hours=120"));
    assert(strstr(url, "current=") && strstr(url, "hourly=") && strstr(url, "daily="));
    assert(strstr(url, "uv_index") && strstr(url, "precipitation_probability") && strstr(url, "moonset"));
    assert(strchr(url, ' ') == nullptr);

    place_t sydney = {.name = "Sydney", .latitude = -33.8688, .longitude = 151.2093};
    openmeteo_url(url, sizeof url, &sydney);
    assert(strstr(url, "latitude=-33.8688&longitude=151.2093"));

    char small[40];
    assert(openmeteo_url(small, sizeof small, &PLACE_DEFAULT) == 0);   /* does not fit: no half URL */
}

static void check_day(void)
{
    weather_rec_t w;
    size_t n = make("2026-11-02T13:30", 1);
    assert(openmeteo_parse(reply, n, &w) == OPENMETEO_OK);
    assert(strcmp(w.zone, "America/Toronto") == 0);

    assert(w.temp.valid && w.temp.v == 180 && w.feels.valid && w.feels.v == 158);
    assert(w.code.valid && w.code.v == 3 && w.is_day.valid && w.is_day.v == 1);
    assert(w.wind.valid && w.wind.v == 12 && w.wind_from.valid && w.wind_from.v == 209);

    assert(w.high.v == 181 && w.low.v == 71);
    assert(w.sunrise.v == 6 * 60 + 54 && w.sunset.v == 17 * 60 + 6);
    assert(w.moonrise.valid && w.moonrise.v == 12);
    assert(!w.moonset.valid);   /* null: a dash on the page, not 0 */

    /* the hours start at the hour of "now" and the current values come from that hour */
    assert(w.hours[0].minute.v == 13 * 60 && w.hours[5].minute.v == 18 * 60);
    assert(w.hours[0].temp.v == 177 && w.hours[5].temp.v == -146);
    assert(w.hours[2].code.v == 61 && w.hours[2].rain.v == 70 && w.hours[5].is_day.v == 0);
    assert(!w.hours[5].rain.valid);
    assert(w.rain.valid && w.rain.v == 1);
    assert(w.uv.valid && w.uv.v == 3);

    /* the next four days start tomorrow; 2026-11-03 is a Tuesday */
    assert(w.days[0].weekday.v == 2 && w.days[3].weekday.v == 5);
    assert(w.days[0].code.v == 51 && w.days[0].high.v == 187 && w.days[0].low.v == 122);
    assert(w.days[0].rain.v == 13 && w.days[2].rain.v == 81);
    assert(!w.days[3].rain.valid);

    /* by day the next sunrise is tomorrow's */
    assert(w.next_sunrise.valid && w.next_sunrise.v == 6 * 60 + 56);
}

static void check_night(void)
{
    weather_rec_t w;
    /* before dawn the next sunrise is today's; after dark it is tomorrow's */
    size_t n = make("2026-11-02T05:30", 0);
    assert(openmeteo_parse(reply, n, &w) == OPENMETEO_OK);
    assert(w.next_sunrise.v == 6 * 60 + 54);
    /* no hourly entry for 05:00 in this reply: the hours stay missing instead of being shifted */
    assert(!w.hours[0].temp.valid && !w.hours[0].minute.valid);
    assert(w.temp.valid && w.high.valid);

    n = make("2026-11-02T19:10", 0);
    assert(openmeteo_parse(reply, n, &w) == OPENMETEO_OK);
    assert(w.is_day.valid && w.is_day.v == 0 && w.next_sunrise.v == 6 * 60 + 56);
}

static void check_precip(void)
{
    weather_rec_t w;
    char text[200];
    struct { const char *temp; const char *mm; int code; int want; } cases[] = {
        {"14.4", "0.0", 3, 3},     /* dry stays dry */
        {"14.4", "0.1", 3, 51},    /* a trace under an overcast code: drizzle */
        {"14.4", "0.2", 0, 51},
        {"14.4", "0.3", 3, 61},    /* more: light rain */
        {"14.4", "1.5", 45, 61},
        {"-2.0", "0.4", 3, 71},    /* below freezing: snow */
        {"14.4", "0.5", 65, 65},   /* the model already says rain: unchanged */
        {"14.4", "0.5", 95, 95},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        int n = snprintf(text, sizeof text,
                         "{\"current\":{\"time\":\"2026-11-02T13:30\",\"temperature_2m\":%s,\"weather_code\":%d,"
                         "\"precipitation\":%s}}", cases[i].temp, cases[i].code, cases[i].mm);
        assert(openmeteo_parse(text, (size_t)n, &w) == OPENMETEO_OK);
        assert(w.code.valid && w.code.v == cases[i].want);
    }

    /* no precipitation field: the code is used as sent */
    const char *none = "{\"current\":{\"time\":\"2026-11-02T13:30\",\"weather_code\":3}}";
    assert(openmeteo_parse(none, strlen(none), &w) == OPENMETEO_OK && w.code.v == 3);

    char url[OPENMETEO_URL_MAX];
    openmeteo_url(url, sizeof url, &PLACE_DEFAULT);
    assert(strstr(url, "wind_direction_10m,precipitation"));
}

static void check_missing(void)
{
    weather_rec_t w;

    /* a field the reply leaves out is missing and the rest is still read */
    const char *no_feels = "{\"current\":{\"time\":\"2026-11-02T13:30\",\"temperature_2m\":-4.4,\"weather_code\":71}}";
    assert(openmeteo_parse(no_feels, strlen(no_feels), &w) == OPENMETEO_OK);
    assert(w.temp.valid && w.temp.v == -44 && w.code.v == 71);
    assert(!w.feels.valid && !w.is_day.valid && !w.wind.valid && !w.high.valid && !w.uv.valid);
    assert(!w.hours[0].temp.valid && !w.days[0].high.valid && !w.next_sunrise.valid);

    /* no time at all: the current values still show, the lists stay empty */
    const char *no_time = "{\"current\":{\"temperature_2m\":12.0}}";
    assert(openmeteo_parse(no_time, strlen(no_time), &w) == OPENMETEO_OK);
    assert(w.temp.v == 120 && !w.hours[0].temp.valid && !w.sunrise.valid);

    /* a value that cannot be a number is missing, not 0 */
    const char *text = "{\"current\":{\"temperature_2m\":\"warm\",\"weather_code\":null}}";
    assert(openmeteo_parse(text, strlen(text), &w) == OPENMETEO_OK);
    assert(!w.temp.valid && !w.code.valid);
}

static void check_failures(void)
{
    weather_rec_t w;
    size_t n = make("2026-11-02T13:30", 1);

    assert(openmeteo_parse("", 0, &w) == OPENMETEO_BAD_JSON);
    assert(openmeteo_parse("not json", 8, &w) == OPENMETEO_BAD_JSON);
    assert(openmeteo_parse("[1,2]", 5, &w) == OPENMETEO_BAD_JSON);
    assert(openmeteo_parse(reply, n - 20, &w) == OPENMETEO_BAD_JSON);   /* cut off in transit */

    const char *err = "{\"error\":true,\"reason\":\"Latitude must be in range of -90 to 90\xC2\xB0.\"}";
    assert(openmeteo_parse(err, strlen(err), &w) == OPENMETEO_API_ERROR);
    const char *empty = "{\"latitude\":1}";
    assert(openmeteo_parse(empty, strlen(empty), &w) == OPENMETEO_NO_DATA);

    /* a failed parse leaves a zeroed record, never half of an old one */
    weather_rec_t zero = {};
    memset(&w, 0xAB, sizeof w);
    (void)openmeteo_parse("{", 1, &w);
    assert(memcmp(&w, &zero, sizeof w) == 0);

    /* every prefix of a good reply is rejected or parsed without reading past the end */
    for (size_t k = 0; k < n; k += 7) {
        (void)openmeteo_parse(reply, k, &w);
    }
}

static size_t add(size_t n, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int k = vsnprintf(reply + n, sizeof reply - n, fmt, ap);
    va_end(ap);
    assert(k >= 0 && (size_t)k < sizeof reply - n);
    return n + (size_t)k;
}

/* One hourly column: WEATHER_HOURS values of `value`, or the times from 23:00 on 2026-12-28. */
static size_t add_column(size_t n, const char *name, const char *value)
{
    n = add(n, "\"%s\":[", name);
    for (int i = 0; i < WEATHER_HOURS; i++) {
        if (value != nullptr) {
            n = add(n, "%s%s", i ? "," : "", value);
        } else {
            int t = 23 + i;
            n = add(n, "%s\"2026-12-%02dT%02d:00\"", i ? "," : "", 28 + t / 24, t % 24);
        }
    }
    return add(n, "],");
}

/* The widest reply worth expecting: every hour and day filled with the longest values. */
static void check_long_reply(void)
{
    size_t n = add(0, REPLY_HEAD, "2026-12-28T23:45", 0);
    n = add(n, "\"hourly\":{");
    n = add_column(n, "time", nullptr);
    n = add_column(n, "temperature_2m", "-45.5");
    n = add_column(n, "weather_code", "99");
    n = add_column(n, "is_day", "0");
    n = add_column(n, "precipitation_probability", "100");
    n = add_column(n, "uv_index", "11.25");
    reply[n - 1] = '}';
    n = add(n, ",%s", strstr(REPLY_TAIL, "\"daily\""));
    assert(n < OPENMETEO_REPLY_MAX / 2);   /* room to spare */

    static weather_rec_t w;
    assert(openmeteo_parse(reply, n, &w) == OPENMETEO_OK);
    const weather_hour_t *last = &w.hours[WEATHER_HOURS - 1];
    assert(last->minute.valid && last->minute.v == 22 * 60 && last->temp.v == -455 && last->rain.v == 100);

    int first = -1, count = -1, total = 0;
    for (int day = 0; day <= 5; day++) {
        assert(weather_day_hours(&w, day, &first, &count));
        assert(first == total && count == (day == 0 ? 1 : day == 5 ? WEATHER_HOURS - 97 : 24));
        assert(w.hours[first].minute.v == (day == 0 ? 23 * 60 : 0));
        total += count;
    }
    assert(total == WEATHER_HOURS && !weather_day_hours(&w, 6, &first, &count));
    assert(!weather_day_hours(&w, -1, &first, &count));
}

int main(void)
{
    check_long_reply();
    check_url();
    check_day();
    check_night();
    check_precip();
    check_missing();
    check_failures();
    /* air quality: its own URL and a small reply */
    {
        char url[OPENMETEO_AIR_URL_MAX];
        assert(openmeteo_air_url(url, sizeof url, &PLACE_DEFAULT) > 0);
        assert(strstr(url, "air-quality-api.open-meteo.com") && strstr(url, "current=us_aqi"));
        assert(strstr(url, "latitude=43.7001&longitude=-79.4163"));
        char small[20];
        assert(openmeteo_air_url(small, sizeof small, &PLACE_DEFAULT) == 0);

        opt_i16_t aqi = {.valid = true, .v = 99};
        const char *ok = "{\"current\":{\"time\":\"2026-11-04T19:00\",\"us_aqi\":42}}";
        assert(openmeteo_parse_air(ok, strlen(ok), &aqi) == OPENMETEO_OK && aqi.valid && aqi.v == 42);
        const char *zero = "{\"current\":{\"us_aqi\":0}}";
        assert(openmeteo_parse_air(zero, strlen(zero), &aqi) == OPENMETEO_OK && aqi.valid && aqi.v == 0);
        const char *null_aqi = "{\"current\":{\"us_aqi\":null}}";
        assert(openmeteo_parse_air(null_aqi, strlen(null_aqi), &aqi) == OPENMETEO_OK && !aqi.valid);
        const char *absurd = "{\"current\":{\"us_aqi\":900}}";
        assert(openmeteo_parse_air(absurd, strlen(absurd), &aqi) == OPENMETEO_OK && !aqi.valid);
        const char *none = "{\"latitude\":1}";
        assert(openmeteo_parse_air(none, strlen(none), &aqi) == OPENMETEO_NO_DATA && !aqi.valid);
        const char *err = "{\"error\":true,\"reason\":\"x\"}";
        assert(openmeteo_parse_air(err, strlen(err), &aqi) == OPENMETEO_API_ERROR);
        assert(openmeteo_parse_air("<html>", 6, &aqi) == OPENMETEO_BAD_JSON);
    }
    return 0;
}
