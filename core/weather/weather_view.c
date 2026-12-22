#include "weather/weather_view.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "clockfmt.h"

constexpr int DAY_MIN = 24 * 60;

weather_state_t weather_view_state(bool received, rec_freshness_t freshness, bool wifi_lost, uint32_t waited_ms)
{
    if (received) {
        return freshness == REC_FRESH ? WEATHER_VIEW_READY : WEATHER_VIEW_OLD;
    }
    return wifi_lost ? WEATHER_VIEW_NO_WIFI : waited_ms >= WEATHER_WAIT_MS ? WEATHER_VIEW_NO_ANSWER : WEATHER_VIEW_LOADING;
}

/* How many of the record's hours have gone by. A clock that is a little behind the record, or no clock, is none. */
static int hours_gone(const weather_rec_t *w, opt_i16_t now_minute)
{
    opt_i16_t start = w->hours[0].minute;
    if (!now_minute.valid || !start.valid) {
        return 0;
    }
    int since = (now_minute.v - start.v + DAY_MIN) % DAY_MIN;
    return since < DAY_MIN / 2 ? since / 60 : 0;
}

void weather_chart(const weather_rec_t *w, int day, opt_i16_t now_minute, weather_chart_t *out)
{
    memset(out, 0, sizeof *out);
    out->peak = -1;
    int first = hours_gone(w, now_minute), count = WEATHER_CHART_HOURS;
    if (day == 0) {
        out->from_now = 1;
    } else if (!weather_day_hours(w, day, &first, &count)) {
        first = count = 0;
    }
    count = count < WEATHER_CHART_HOURS ? count : WEATHER_CHART_HOURS;   /* a day of 25 hours loses its last */
    out->first = (int16_t)first;
    out->count = (int8_t)count;
    for (int i = 0; i < WEATHER_CHART_HOURS; i++) {
        const weather_hour_t none = {}, *h = i < count ? &w->hours[first + i] : &none;
        out->temp[i] = h->temp.valid ? (float)h->temp.v / 10 : NAN;
        out->minute[i] = h->minute.valid ? h->minute.v : -1;
        int rain = h->rain.valid ? h->rain.v : 0;
        out->rain[i] = (uint8_t)(rain < WEATHER_RAIN_BAR ? 0 : rain > 100 ? 100 : rain);
        out->glyph[i] = (uint8_t)weather_glyph(h->code, h->is_day);
        out->night[i] = h->is_day.valid && h->is_day.v == 0;
        if (out->rain[i] >= WEATHER_RAIN_POSSIBLE && (out->peak < 0 || out->rain[i] > out->rain[out->peak])) {
            out->peak = (int8_t)i;
        }
    }
    if (out->peak < 0) {   /* dry: no row of slivers, the line takes the room */
        memset(out->rain, 0, sizeof out->rain);
    }
}

/* When hour `i` of the chart starts, or ends the chart; from the hour before when its own time is missing. */
static int time_of(const weather_chart_t *c, int i)
{
    for (int back = 0; back <= i; back++) {
        if (i - back < c->count && c->minute[i - back] >= 0) {
            return (c->minute[i - back] + 60 * back) % DAY_MIN;
        }
    }
    return -1;
}

static const char *kind_word(weather_glyph_t kind)
{
    switch (kind) {
    case WEATHER_GLYPH_DRIZZLE: return "Drizzle";
    case WEATHER_GLYPH_STORM:   return "Storm";
    case WEATHER_GLYPH_SNOW:    return "Snow";
    case WEATHER_GLYPH_SLEET:   return "Freezing rain";
    default:                    return "Rain";
    }
}

/* What falls in the hours from..to: what most of them have, the worse one of two that are equal. Hours with a high chance
 * under a dry sky, and dry days, go by the temperature. */
static const char *falling(const weather_chart_t *c, int from, int to)
{
    static const weather_glyph_t WORST_FIRST[] = {WEATHER_GLYPH_STORM, WEATHER_GLYPH_SLEET, WEATHER_GLYPH_SNOW,
                                                  WEATHER_GLYPH_RAIN, WEATHER_GLYPH_DRIZZLE};
    int most = 0;
    weather_glyph_t kind = WEATHER_GLYPH_NONE;
    for (size_t k = 0; k < sizeof WORST_FIRST / sizeof WORST_FIRST[0]; k++) {
        int n = 0;
        for (int i = from; i <= to; i++) {
            n += c->glyph[i] == WORST_FIRST[k];
        }
        if (n > most) {
            most = n;
            kind = WORST_FIRST[k];
        }
    }
    if (kind == WEATHER_GLYPH_NONE) {
        float sum = 0;
        int   n = 0;
        for (int i = from; i <= to; i++) {
            if (!isnan(c->temp[i])) {
                sum += c->temp[i];
                n++;
            }
        }
        kind = n > 0 && sum / (float)n <= 0 ? WEATHER_GLYPH_SNOW : WEATHER_GLYPH_RAIN;
    }
    return kind_word(kind);
}

void weather_rain_line(char *buf, size_t cap, const weather_rec_t *w, const weather_chart_t *c, bool use24)
{
    int from = -1, to = -1;
    bool known = false;
    for (int i = 0; i < c->count; i++) {
        known = known || w->hours[c->first + i].rain.valid;
        if (c->rain[i] >= WEATHER_RAIN_LIKELY) {
            from = from < 0 ? i : from;
            to = i;
        } else if (from >= 0) {
            break;
        }
    }
    if (!known) {
        snprintf(buf, cap, "%s", "");
        return;
    }
    if (from < 0 && c->peak >= 0) {
        snprintf(buf, cap, "%s possible", falling(c, c->peak, c->peak));
        return;
    }
    if (from < 0) {
        snprintf(buf, cap, strcmp(falling(c, 0, c->count - 1), "Snow") == 0 ? "No snow expected" : "No rain expected");
        return;
    }
    const char *word = falling(c, from, to);
    char start[12], end[12];
    int  start_minute = time_of(c, from), end_minute = time_of(c, to + 1);
    weather_time_text(start, sizeof start, start_minute, use24);
    weather_time_text(end, sizeof end, end_minute, use24);
    bool at_start = from == 0, at_end = to == c->count - 1;
    if (at_start && at_end) {
        snprintf(buf, cap, "%s likely all day", word);
    } else if (start_minute < 0 || end_minute < 0) {
        snprintf(buf, cap, "%s likely", word);
    } else if (at_start) {
        snprintf(buf, cap, "%s likely until %s", word, end);
    } else if (at_end) {
        snprintf(buf, cap, "%s likely from %s", word, start);
    } else {
        snprintf(buf, cap, "%s likely %s to %s", word, start, end);
    }
}

weather_day_t weather_day_tile(const weather_rec_t *w, int day, opt_i16_t now_minute)
{
    weather_day_t d = {};
    if (day > 0) {
        d = day < WEATHER_VIEW_DAYS ? w->days[day - 1] : d;
    } else {
        d = (weather_day_t){.code = w->code, .high = w->high, .low = w->low};
        int first = 0, count = 0;
        if (weather_day_hours(w, 0, &first, &count)) {
            /* A higher WMO code is worse weather; the forecast's own code of a day is chosen the same way. */
            for (int i = hours_gone(w, now_minute); i < first + count; i++) {
                const weather_hour_t *h = &w->hours[i];
                bool known = weather_glyph(h->code, h->is_day) != WEATHER_GLYPH_NONE;
                if (known && (weather_glyph(d.code, h->is_day) == WEATHER_GLYPH_NONE || h->code.v > d.code.v)) {
                    d.code = h->code;
                }
                if (h->rain.valid && (!d.rain.valid || h->rain.v > d.rain.v)) {
                    d.rain = h->rain;
                }
            }
        }
    }
    if (d.rain.valid && d.rain.v < WEATHER_RAIN_POSSIBLE) {
        d.rain = (opt_i16_t){};
    }
    return d;
}

weather_sun_t weather_sun(const weather_rec_t *w, opt_i16_t now)
{
    /* Where the sun does not set or rise the service gives the same time for both. */
    bool both = w->sunrise.valid && w->sunset.valid && w->sunrise.v < w->sunset.v;
    if (!both) {
        return (weather_sun_t){};
    }
    if (!now.valid) {
        now = w->hours[0].minute;
    }
    if (!now.valid) {
        return (weather_sun_t){};
    }
    if (now.v < w->sunrise.v) {
        return (weather_sun_t){.state = WEATHER_SUN_RISES_TODAY, .minute = w->sunrise};
    }
    if (now.v < w->sunset.v) {
        return (weather_sun_t){.state = WEATHER_SUN_SETS, .minute = w->sunset, .rose = w->sunrise,
                               .share = (float)(now.v - w->sunrise.v) / (float)(w->sunset.v - w->sunrise.v)};
    }
    return (weather_sun_t){.state = WEATHER_SUN_RISES_TOMORROW, .minute = w->next_sunrise};
}

void weather_degrees_text(char *buf, size_t cap, opt_i16_t tenths_c, bool fahrenheit)
{
    if (tenths_c.valid) {
        snprintf(buf, cap, "%d\xC2\xB0", weather_degrees(tenths_c.v, fahrenheit));
    } else {
        snprintf(buf, cap, "--");
    }
}

void weather_time_text(char *buf, size_t cap, int minute, bool use24)
{
    char time[16], half[4];
    int  hour = minute < 0 ? -1 : minute / 60, rest = minute < 0 ? 0 : minute % 60;
    clockfmt_time(time, sizeof time, half, sizeof half, hour, rest, use24);
    if (half[0] == '\0') {
        snprintf(buf, cap, "%s", time);
    } else if (rest == 0) {
        snprintf(buf, cap, "%d %s", hour % 12 == 0 ? 12 : hour % 12, half);
    } else {
        snprintf(buf, cap, "%s %s", time, half);
    }
}
