#include "flights/flights.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

bool flight_has_route(const flight_t *f)
{
    return f->from[0] != '\0' && f->to[0] != '\0';
}

bool flight_emergency(const flight_t *f)
{
    return f->squawk == 7500 || f->squawk == 7600 || f->squawk == 7700;
}

/* An integer with a comma every three digits. */
static size_t fmt_grouped(char *buf, size_t cap, int32_t v)
{
    if (cap == 0) {
        return 0;
    }
    char digits[16];
    int n = snprintf(digits, sizeof digits, "%lld", (long long)llabs(v));
    char out[24];
    size_t o = 0;
    if (v < 0) {
        out[o++] = '-';
    }
    for (int i = 0; i < n; i++) {
        if (i > 0 && (n - i) % 3 == 0) {
            out[o++] = ',';
        }
        out[o++] = digits[i];
    }
    out[o] = '\0';
    return (size_t)snprintf(buf, cap, "%s", out);
}

size_t flights_fmt_alt(char *buf, size_t cap, int32_t feet)
{
    return fmt_grouped(buf, cap, feet);
}

size_t flights_fmt_vrate(char *buf, size_t cap, int32_t fpm)
{
    return fmt_grouped(buf, cap, fpm < 0 ? -fpm : fpm);
}

size_t flights_fmt_dist(char *buf, size_t cap, int32_t tenths)
{
    if (tenths < 0) {
        tenths = 0;
    }
    if (tenths % 10 == 0) {
        return (size_t)snprintf(buf, cap, "%d", (int)(tenths / 10));
    }
    return (size_t)snprintf(buf, cap, "%d.%d", (int)(tenths / 10), (int)(tenths % 10));
}

size_t flights_fmt_heading(char *buf, size_t cap, int32_t degrees)
{
    if (degrees < 0) {
        return (size_t)snprintf(buf, cap, "-");
    }
    return (size_t)snprintf(buf, cap, "%03d", (int)(degrees % 360));
}

/* ---- units and radius ---- */

static bool metric(int units)
{
    return units == FLIGHT_UNITS_METRIC;
}

int flights_radius_nm(int step, int units)
{
    static const int AVIATION[FLIGHT_RADIUS_STEPS] = {25, 50, 100};
    static const int METRIC[FLIGHT_RADIUS_STEPS] = {27, 54, 108};   /* 50, 100 and 200 km, rounded up */
    if (step < 0 || step >= FLIGHT_RADIUS_STEPS) {
        step = FLIGHT_RADIUS_DEFAULT_STEP;
    }
    return metric(units) ? METRIC[step] : AVIATION[step];
}

/* A radius in km, to the nearest 5. */
static int radius_km(int radius_nm)
{
    return (int)lround(radius_nm * 1.852 / 5.0) * 5;
}

size_t flights_fmt_radius(char *buf, size_t cap, int radius_nm, int units)
{
    if (metric(units)) {
        return (size_t)snprintf(buf, cap, "%d km", radius_km(radius_nm));
    }
    return (size_t)snprintf(buf, cap, "%d nm", radius_nm);
}

size_t flights_fmt_ring(char *buf, size_t cap, int radius_nm, int units)
{
    if (metric(units)) {
        return (size_t)snprintf(buf, cap, "%d", radius_km(radius_nm) / 2);
    }
    if (radius_nm % 2 != 0) {
        return (size_t)snprintf(buf, cap, "%d.5", radius_nm / 2);   /* 25 nm: the inner ring is 12.5 */
    }
    return (size_t)snprintf(buf, cap, "%d", radius_nm / 2);
}

size_t flights_fmt_outer(char *buf, size_t cap, int radius_nm, int units)
{
    return (size_t)snprintf(buf, cap, "%d", metric(units) ? radius_km(radius_nm) : radius_nm);
}

const char *flights_unit_alt(int units)
{
    return metric(units) ? "m" : "ft";
}

const char *flights_unit_speed(int units)
{
    return metric(units) ? "km/h" : "kt";
}

const char *flights_unit_dist(int units)
{
    return metric(units) ? "km" : "nm";
}

const char *flights_unit_vrate(int units)
{
    return metric(units) ? "m/s" : "ft/min";
}

size_t flights_fmt_alt_u(char *buf, size_t cap, int32_t feet, int units)
{
    if (!metric(units)) {
        return flights_fmt_alt(buf, cap, feet);
    }
    return fmt_grouped(buf, cap, (int32_t)(lround(feet * 0.3048 / 10.0) * 10));
}

size_t flights_fmt_speed_u(char *buf, size_t cap, int32_t knots, int units)
{
    return (size_t)snprintf(buf, cap, "%ld", metric(units) ? lround(knots * 1.852) : (long)knots);
}

size_t flights_fmt_dist_u(char *buf, size_t cap, int32_t tenths_nm, int units)
{
    if (!metric(units)) {
        return flights_fmt_dist(buf, cap, tenths_nm);
    }
    double km = (tenths_nm < 0 ? 0 : tenths_nm) / 10.0 * 1.852;
    if (km >= 9.95) {
        return (size_t)snprintf(buf, cap, "%ld", lround(km));
    }
    long tenths = lround(km * 10.0);
    return (size_t)(tenths % 10 == 0 ? snprintf(buf, cap, "%ld", tenths / 10) : snprintf(buf, cap, "%ld.%ld", tenths / 10, tenths % 10));
}

size_t flights_fmt_vrate_u(char *buf, size_t cap, int32_t fpm, int units)
{
    if (!metric(units)) {
        return flights_fmt_vrate(buf, cap, fpm);
    }
    long tenths = lround(labs(fpm) * 0.00508 * 10.0);
    return (size_t)snprintf(buf, cap, "%ld.%ld", tenths / 10, tenths % 10);
}

const char *flights_compass(int32_t degrees)
{
    static const char *const NAMES[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    if (degrees < 0) {
        return "";
    }
    return NAMES[((degrees % 360) * 2 + 45) / 90 % 8];
}
