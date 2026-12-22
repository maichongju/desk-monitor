#include "home_text.h"

#include <stdio.h>

#include "clockfmt.h"

/* The condition words are too long to stand before a time, and "Light" or "Heavy" may not hold until then. */
static const char *falling(weather_glyph_t kind)
{
    switch (kind) {
    case WEATHER_GLYPH_DRIZZLE: return "Drizzle";
    case WEATHER_GLYPH_RAIN:    return "Rain";
    case WEATHER_GLYPH_STORM:   return "Storm";
    case WEATHER_GLYPH_SNOW:    return "Snow";
    case WEATHER_GLYPH_SLEET:   return "Sleet";
    default:                    return nullptr;
    }
}

void home_weather_line(char *buf, size_t cap, opt_i16_t code, opt_i16_t is_day, opt_i16_t until, bool use24)
{
    const char *word = until.valid ? falling(weather_glyph(code, is_day)) : nullptr;
    if (word == nullptr) {
        snprintf(buf, cap, "%s", weather_condition(code, is_day));
        return;
    }
    char time[16], half[4];
    int hour = until.v / 60, minute = until.v % 60;
    clockfmt_time(time, sizeof time, half, sizeof half, hour, minute, use24);
    if (!use24 && minute == 0) {
        snprintf(time, sizeof time, "%d", hour % 12 == 0 ? 12 : hour % 12);
    }
    snprintf(buf, cap, half[0] != '\0' ? "%s until %s %s" : "%s until %s", word, time, half);
}

void home_done_line(char *buf, size_t cap, int now_minute, int remaining, bool use24, bool narrow)
{
    constexpr int DAY = 24 * 60;
    buf[0] = '\0';
    if (now_minute < 0 || remaining < 0) {
        return;
    }
    int at = now_minute + remaining, days = at / DAY;
    if (days >= 2) {
        snprintf(buf, cap, "Done in %d days", days);
        return;
    }
    char time[16], half[4];
    clockfmt_time(time, sizeof time, half, sizeof half, at % DAY / 60, at % DAY % 60, use24);
    snprintf(buf, cap, "%s %s%s%s", narrow && !use24 ? "Done" : narrow || days == 0 ? "Done at" : "Done tomorrow,", time, half[0] != '\0' ? " " : "", half);
}
