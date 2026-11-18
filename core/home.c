#include "home.h"

#include <stdio.h>

home_sky_t home_sky(const weather_rec_t *w)
{
    switch (weather_glyph(w->code, w->is_day)) {
    case WEATHER_GLYPH_OVERCAST:
    case WEATHER_GLYPH_FOG:
        return HOME_SKY_CLOUDY;
    case WEATHER_GLYPH_DRIZZLE:
    case WEATHER_GLYPH_RAIN:
    case WEATHER_GLYPH_SLEET:
        return HOME_SKY_RAIN;
    case WEATHER_GLYPH_SNOW:
        return HOME_SKY_SNOW;
    case WEATHER_GLYPH_STORM:
        return HOME_SKY_STORM;
    default:
        return HOME_SKY_CLEAR;
    }
}

bool home_is_dark(const weather_rec_t *w)
{
    return w->is_day.valid && w->is_day.v == 0;
}

bool home_show_feels(const weather_rec_t *w, bool fahrenheit)
{
    if (!w->temp.valid || !w->feels.valid) {
        return false;
    }
    int diff = weather_degrees(w->feels.v, fahrenheit) - weather_degrees(w->temp.v, fahrenheit);
    return (diff < 0 ? -diff : diff) >= HOME_FEELS_MIN_DIFF;
}

bool home_show_wind(const weather_rec_t *w)
{
    return w->wind.valid && w->wind.v >= HOME_WIND_MIN_KMH;
}

bool home_show_aqi(const weather_rec_t *w)
{
    return w->aqi.valid && w->aqi.v >= HOME_AQI_MIN;
}

bool home_show_rain(opt_i16_t pct)
{
    return pct.valid && pct.v >= HOME_RAIN_MIN_PCT;
}

opt_i16_t home_sun_event(const weather_rec_t *w, bool *sunset)
{
    bool day = !home_is_dark(w);
    if (sunset != nullptr) {
        *sunset = day;
    }
    return day ? w->sunset : w->next_sunrise;
}

home_pc_t home_pc(const sys_rec_t *sys, bool linked)
{
    home_pc_t pc = {};
    if (!linked) {
        return pc;
    }
    if (sys->cpu_usage.valid) {
        pc.cpu = true;
        pc.cpu_pct = (int)(sys->cpu_usage.v + 0.5f);
    }
    if (sys->gpu_temp.valid) {
        pc.gpu = true;
        pc.gpu_temp = (int)(sys->gpu_temp.v + 0.5f);
    }
    pc.net = sys->net_rx.valid && sys->net_tx.valid;
    return pc;
}

bool home_pc_any(const home_pc_t *pc)
{
    return pc->cpu || pc->gpu || pc->net;
}

bool home_print_in_slot(const printer_rec_t *p, bool linked)
{
    if (!linked || p == nullptr) {
        return false;
    }
    return printer_active(p) || p->state == PRINTER_FINISHED;
}

int home_slot_count(bool print_in_slot)
{
    return print_in_slot ? 2 : 1;
}

int home_slot_auto(bool print_in_slot, bool focus_active)
{
    if (print_in_slot && !focus_active) {
        return 0;   /* Print */
    }
    return print_in_slot ? 1 : 0;   /* Focus, the last item */
}

void home_fmt_rate(char *buf, size_t n, float mb_per_s)
{
    if (mb_per_s < 0.0f) {
        mb_per_s = 0.0f;
    }
    if (mb_per_s < 9.95f) {
        snprintf(buf, n, "%.1f", (double)mb_per_s);
    } else {
        snprintf(buf, n, "%d", (int)(mb_per_s + 0.5f));
    }
}
