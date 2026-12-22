#include "weather_presets.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static opt_i16_t val(int v)
{
    return (opt_i16_t){.valid = true, .v = (int16_t)v};
}

/* A calm afternoon with no extras: nothing reaches a threshold of the design. Presets change what they
 * want to show. */
static void base(weather_rec_t *w, const char *city, int code, bool day, int temp_tenths)
{
    memset(w, 0, sizeof *w);
    snprintf(w->city, sizeof w->city, "%s", city);
    w->temp = val(temp_tenths);
    w->feels = val(temp_tenths + 10);
    w->code = val(code);
    w->is_day = val(day);
    w->high = val(temp_tenths + 30);
    w->low = val(temp_tenths - 50);
    w->rain = val(5);
    w->wind = val(10);
    w->wind_from = val(270);
    w->uv = val(1);
    w->aqi = val(28);
    w->sunrise = val(6 * 60 + 12);
    w->sunset = val(19 * 60 + 48);
    w->next_sunrise = day ? val(6 * 60 + 13) : val(6 * 60 + 12);
    w->moonrise = val(21 * 60 + 5);
    w->moonset = val(8 * 60 + 40);
    int start = day ? 14 * 60 : 22 * 60;
    static const int WAVE[] = {0, 5, 9, 10, 9, 5, 0, -5, -9, -10, -9, -5};   /* tenths of a degree, per 2 hours */
    for (int i = 0; i < WEATHER_HOURS; i++) {
        int m = (start + 60 * (i + 1)) % (24 * 60);
        int t = i < 6 ? temp_tenths - 5 * i : temp_tenths - 25 + 4 * WAVE[(i - 6) / 2 % 12];
        w->hours[i] = (weather_hour_t){.minute = val(m), .code = val(code),
                                       .is_day = val(m >= 6 * 60 && m < 20 * 60),
                                       .temp = val(t), .rain = val(5)};
    }
    for (int i = 0; i < WEATHER_DAYS; i++) {
        w->days[i] = (weather_day_t){.weekday = val((3 + i) % 7), .code = val(code),
                                     .high = val(temp_tenths + 30 - 10 * i), .low = val(temp_tenths - 50),
                                     .rain = val(10)};
    }
}

/* The sky clears in `hours` hours, so the page can say when the rain or snow stops. */
static void stops_after(weather_rec_t *w, int hours)
{
    for (int i = hours; i < WEATHER_HOURS; i++) {
        w->hours[i].code = val(3);
    }
}

static void clear_day(weather_rec_t *w)    { base(w, "Toronto", 0, true, 215); }
static void clear_night(weather_rec_t *w)  { base(w, "Toronto", 0, false, 120); w->uv = val(0); }
static void partly_day(weather_rec_t *w)   { base(w, "Toronto", 2, true, 185); }
static void partly_night(weather_rec_t *w) { base(w, "Toronto", 2, false, 110); w->uv = val(0); }
static void overcast(weather_rec_t *w)     { base(w, "Toronto", 3, true, 140); }
static void fog(weather_rec_t *w)          { base(w, "Toronto", 45, true, 80); }
static void drizzle(weather_rec_t *w)      { base(w, "Toronto", 53, true, 110); w->rain = val(40); }
static void rain(weather_rec_t *w)
{
    base(w, "Toronto", 63, true, 95);
    w->rain = val(80);
    static const int chance[] = {60, 80, 100, 30, 20};   /* the hours row shows these; 100% is the widest */
    for (int i = 0; i < 5; i++) {
        w->hours[i + 1].rain = val(chance[i]);
    }
    stops_after(w, 7);
}
static void storm(weather_rec_t *w)        { base(w, "Toronto", 95, true, 230); w->rain = val(90); w->wind = val(45); }
static void snow(weather_rec_t *w)         { base(w, "Toronto", 73, true, -40); w->rain = val(70); w->feels = val(-110); stops_after(w, 8); }
static void sleet(weather_rec_t *w)        { base(w, "Toronto", 67, true, 5); w->rain = val(60); }

/* Each extra just at its threshold (design.md: rain 20, wind 25, UV 3, feels-like 3 degrees apart). */
static void at_thresholds(weather_rec_t *w)
{
    base(w, "Toronto", 2, true, 200);
    w->rain = val(20);
    w->wind = val(25);
    w->uv = val(3);
    w->feels = val(230);
}

/* One below each threshold: no extra may appear and leave a gap. */
static void below_thresholds(weather_rec_t *w)
{
    base(w, "Toronto", 2, true, 200);
    w->rain = val(19);
    w->wind = val(24);
    w->uv = val(2);
    w->feels = val(229);
}

static void all_extras(weather_rec_t *w)
{
    base(w, "Toronto", 63, true, 80);
    w->rain = val(85);
    w->wind = val(55);
    w->uv = val(9);
    w->aqi = val(135);
    w->feels = val(10);
}

static void uv_bands(weather_rec_t *w)
{
    base(w, "Toronto", 0, true, 300);
    w->uv = val(11);
}

static void smoky_air(weather_rec_t *w)
{
    base(w, "Toronto", 45, true, 180);
    w->aqi = val(187);
}

static void moderate_air(weather_rec_t *w)
{
    base(w, "Toronto", 3, true, 160);
    w->aqi = val(64);
}

static void missing_all(weather_rec_t *w)
{
    memset(w, 0, sizeof *w);
    snprintf(w->city, sizeof w->city, "Toronto");
}

static void missing_some(weather_rec_t *w)
{
    base(w, "Toronto", 2, true, 190);
    w->feels = (opt_i16_t){0};
    w->rain = (opt_i16_t){0};
    w->wind = (opt_i16_t){0};
    w->uv = (opt_i16_t){0};
    w->aqi = (opt_i16_t){0};
    w->high = (opt_i16_t){0};
    w->moonrise = (opt_i16_t){0};
    w->moonset = (opt_i16_t){0};
    w->hours[2].temp = (opt_i16_t){0};
    w->hours[4] = (weather_hour_t){0};
    w->days[1].high = (opt_i16_t){0};
    w->days[3] = (weather_day_t){0};
}

static void unknown_code(weather_rec_t *w)
{
    base(w, "Toronto", 3, true, 150);
    w->code = val(123);
    w->hours[1].code = val(123);
    w->days[0].code = val(123);
}

static void long_city(weather_rec_t *w)
{
    base(w, "Llanfairpwllgwyngyllgogerychwyrndrobwllllantysiliogogogoch", 3, true, 120);
}

static void extreme_temps(weather_rec_t *w)
{
    base(w, "Oymyakon", 73, true, -512);
    w->high = val(-480);
    w->low = val(-560);
    w->feels = val(-640);
    w->wind = val(8);
}

static void hot(weather_rec_t *w)
{
    base(w, "Dubai", 0, true, 478);
    w->high = val(492);
    w->low = val(345);
    w->uv = val(11);
    w->feels = val(540);
}

/* Five days of real-looking weather for the Weather page: the hours follow each day's high and low, and rain or snow has
 * its hours. `code` is the sky, `wet` what falls from hour `from` to hour `to` with a chance of `chance` in the middle. */
typedef struct {
    int code, high, low, wet, from, to, chance;
} sky_t;

static int chance_at(const sky_t *d, int hour)
{
    if (d->chance == 0 || hour < d->from || hour > d->to) {
        return 0;
    }
    double off = fabs(hour - (d->from + d->to) / 2.0) / ((d->to - d->from) / 2.0 + 1);
    return (int)lround(d->chance * (1 - .45 * off) / 5) * 5;
}

/* Degrees at hour `i` from today's midnight. */
static double degrees_at(const sky_t days[5], int i)
{
    double at = (i - 12) / 24.0, day = floor(at < 0 ? 0 : at > 4 ? 4 : at);
    int a = (int)day, b = a < 4 ? a + 1 : 4;
    double f = at < 0 ? 0 : at - day > 1 ? 1 : at - day;
    double high = days[a].high * (1 - f) + days[b].high * f, low = days[a].low * (1 - f) + days[b].low * f;
    return low + (high - low) * (.5 - .5 * cos((i % 24 - 3) / 24.0 * 2 * 3.14159265));
}

/* `now` is the hour of the clock; the record's own values are filled in by the caller first. */
static void five_days(weather_rec_t *w, const sky_t days[5], int now, int weekday)
{
    double off = w->temp.v / 10.0 - degrees_at(days, now);   /* the first hours lead over from the temperature now */
    for (int i = 0; i < WEATHER_HOURS; i++) {
        int hour = now + i, day = hour / 24 < 5 ? hour / 24 : 4;
        const sky_t *d = &days[day];
        int chance = chance_at(d, hour % 24), minute = hour % 24 * 60;
        double degrees = degrees_at(days, hour) + (i < 8 ? off * (1 - i / 8.0) : 0);
        w->hours[i] = (weather_hour_t){.minute = val(minute), .code = val(chance >= 40 ? d->wet : d->code),
                                       .is_day = val(minute >= w->sunrise.v && minute < w->sunset.v),
                                       .temp = val((int)lround(degrees * 10)), .rain = val(chance)};
    }
    w->high = val(days[0].high * 10);
    w->low = val(days[0].low * 10);
    for (int i = 0; i < WEATHER_DAYS; i++) {
        const sky_t *d = &days[i + 1];
        int most = 0;
        for (int h = 0; h < 24; h++) {
            most = chance_at(d, h) > most ? chance_at(d, h) : most;
        }
        w->days[i] = (weather_day_t){.weekday = val((weekday + 1 + i) % 7), .code = val(most >= 40 ? d->wet : d->code),
                                     .high = val(d->high * 10), .low = val(d->low * 10), .rain = val(most)};
    }
}

/* Each needs --manual-time with the hour it names. */
static void snow_evening(weather_rec_t *w)   /* 17:48, a Tuesday */
{
    static const sky_t DAYS[5] = {{3, 1, -6, 71, 14, 21, 95}, {2, 2, -5, 71, 1, 4, 15}, {3, 5, 1, 61, 9, 18, 95},
                                  {0, 3, -4}, {3, -1, -9, 73, 4, 13, 75}};
    *w = (weather_rec_t){.city = "Toronto", .temp = val(-20), .feels = val(-80), .code = val(71), .is_day = val(0), .wind = val(18),
                         .wind_from = val(315), .uv = val(0), .aqi = val(28), .sunrise = val(468), .sunset = val(1002),
                         .next_sunrise = val(468)};
    five_days(w, DAYS, 17, 2);
}

static void dry_summer(weather_rec_t *w)   /* 13:20, a Monday */
{
    static const sky_t DAYS[5] = {{0, 29, 18}, {0, 31, 20}, {2, 28, 19}, {3, 24, 17, 61, 13, 20, 90}, {2, 26, 16}};
    *w = (weather_rec_t){.city = "Toronto", .temp = val(270), .feels = val(310), .code = val(0), .is_day = val(1), .wind = val(9),
                         .wind_from = val(225), .uv = val(8), .aqi = val(62), .sunrise = val(342), .sunset = val(1254),
                         .next_sunrise = val(343)};
    five_days(w, DAYS, 13, 1);
}

static void freezing_rain(weather_rec_t *w)   /* 09:41, a Wednesday: the longest words and the widest numbers */
{
    static const sky_t DAYS[5] = {{3, -12, -24, 67, 7, 23, 100}, {3, -14, -27, 67, 0, 23, 100}, {3, -15, -28, 73, 0, 12, 100},
                                  {3, -16, -29}, {3, -13, -22, 73, 3, 7, 55}};
    *w = (weather_rec_t){.city = "Dollard-des-Ormeaux", .temp = val(-180), .feels = val(-290), .code = val(56), .is_day = val(1),
                         .wind = val(104), .wind_from = val(292), .uv = val(11), .aqi = val(168), .sunrise = val(450),
                         .sunset = val(984), .next_sunrise = val(451)};
    five_days(w, DAYS, 9, 3);
}

static const weather_preset_t PRESETS[] = {
    {"Clear day", clear_day},
    {"Clear night", clear_night},
    {"Partly cloudy day", partly_day},
    {"Partly cloudy night", partly_night},
    {"Overcast", overcast},
    {"Fog", fog},
    {"Drizzle", drizzle},
    {"Rain", rain},
    {"Storm", storm},
    {"Snow", snow},
    {"Sleet", sleet},
    {"Extras at threshold", at_thresholds},
    {"Extras just below", below_thresholds},
    {"All extras", all_extras},
    {"UV very high", uv_bands},
    {"Air quality moderate", moderate_air},
    {"Air quality unhealthy", smoky_air},
    {"Missing: everything", missing_all},
    {"Missing: some values", missing_some},
    {"Unknown weather code", unknown_code},
    {"Very long city name", long_city},
    {"Very cold (-51)", extreme_temps},
    {"Very hot (48)", hot},
    {"Five days: snow, 17:48", snow_evening},
    {"Five days: dry summer, 13:20", dry_summer},
    {"Five days: freezing rain, 09:41", freezing_rain},
};

int weather_preset_count(void)
{
    return (int)(sizeof PRESETS / sizeof PRESETS[0]);
}

const weather_preset_t *weather_preset(int index)
{
    return index >= 0 && index < weather_preset_count() ? &PRESETS[index] : nullptr;
}

static const place_t PLACES[] = {
    PLACE_DEFAULT,
    {.name = "Taipei", .latitude = 25.0330, .longitude = 121.5654},
    {.name = "Tokyo", .latitude = 35.6762, .longitude = 139.6503},
    {.name = "London", .latitude = 51.5072, .longitude = -0.1276},
    {.name = "Sydney", .latitude = -33.8688, .longitude = 151.2093},
    {.name = "Reykjavik", .latitude = 64.1466, .longitude = -21.9426},
    {.name = "Tromso", .latitude = 69.6492, .longitude = 18.9553},
    {.name = "Singapore", .latitude = 1.3521, .longitude = 103.8198},
    {.name = "Dubai", .latitude = 25.2048, .longitude = 55.2708},
    {.name = "Honolulu", .latitude = 21.3069, .longitude = -157.8583},
};

int sim_place_count(void)
{
    return (int)(sizeof PLACES / sizeof PLACES[0]);
}

const place_t *sim_place(int index)
{
    return index >= 0 && index < sim_place_count() ? &PLACES[index] : nullptr;
}
