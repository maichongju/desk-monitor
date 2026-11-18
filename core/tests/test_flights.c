#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "flights/flights.h"

static void alt(int32_t ft, const char *want)
{
    char b[32];
    flights_fmt_alt(b, sizeof b, ft);
    if (strcmp(b, want) != 0) {
        fprintf(stderr, "alt %d: got '%s', want '%s'\n", ft, b, want);
    }
    assert(strcmp(b, want) == 0);
}

static void dist(int32_t tenths, const char *want)
{
    char b[32];
    flights_fmt_dist(b, sizeof b, tenths);
    if (strcmp(b, want) != 0) {
        fprintf(stderr, "dist %d: got '%s', want '%s'\n", tenths, b, want);
    }
    assert(strcmp(b, want) == 0);
}

static void heading(int32_t deg, const char *want)
{
    char b[32];
    flights_fmt_heading(b, sizeof b, deg);
    if (strcmp(b, want) != 0) {
        fprintf(stderr, "heading %d: got '%s', want '%s'\n", deg, b, want);
    }
    assert(strcmp(b, want) == 0);
}

static void compass(int32_t deg, const char *want)
{
    const char *got = flights_compass(deg);
    if (strcmp(got, want) != 0) {
        fprintf(stderr, "compass %d: got '%s', want '%s'\n", deg, got, want);
    }
    assert(strcmp(got, want) == 0);
}

int main(void)
{
    alt(0, "0");
    alt(950, "950");
    alt(3200, "3,200");
    alt(14200, "14,200");
    alt(38000, "38,000");
    alt(-200, "-200");          /* below sea level, for example landing at a low airport */
    alt(100000, "100,000");

    dist(92, "9.2");
    dist(120, "12");
    dist(249, "24.9");
    dist(500, "50");
    dist(0, "0");
    dist(5, "0.5");
    dist(-3, "0");              /* never negative */

    heading(55, "055");
    heading(270, "270");
    heading(0, "000");
    heading(-1, "-");
    heading(360, "000");

    compass(0, "N");
    compass(22, "N");
    compass(23, "NE");
    compass(45, "NE");
    compass(90, "E");
    compass(180, "S");
    compass(300, "NW");
    compass(337, "NW");
    compass(338, "N");
    compass(359, "N");
    compass(360, "N");
    compass(-1, "");

    char b[16];
    flights_fmt_vrate(b, sizeof b, -1728);
    assert(strcmp(b, "1,728") == 0);
    flights_fmt_vrate(b, sizeof b, 2100);
    assert(strcmp(b, "2,100") == 0);

    flight_t f = {.callsign = "ACA854", .from = "YYZ", .to = "LHR"};
    assert(flight_has_route(&f));
    f.to[0] = '\0';
    assert(!flight_has_route(&f));
    flight_t none = {};
    assert(!flight_has_route(&none));

    /* a tiny buffer never overruns */
    char tiny[4];
    flights_fmt_alt(tiny, sizeof tiny, 38000);
    assert(strlen(tiny) < sizeof tiny);

    /* ---- radius steps: nautical miles for Aviation, kilometres for Metric ---- */
    assert(flights_radius_nm(0, FLIGHT_UNITS_AVIATION) == 25 && flights_radius_nm(1, FLIGHT_UNITS_AVIATION) == 50 &&
           flights_radius_nm(2, FLIGHT_UNITS_AVIATION) == 100);
    assert(flights_radius_nm(0, FLIGHT_UNITS_METRIC) == 27 && flights_radius_nm(1, FLIGHT_UNITS_METRIC) == 54 &&
           flights_radius_nm(2, FLIGHT_UNITS_METRIC) == 108);
    assert(flights_radius_nm(-1, FLIGHT_UNITS_AVIATION) == 50 && flights_radius_nm(3, FLIGHT_UNITS_METRIC) == 54);   /* the default step */

    char lbl[16];
    flights_fmt_radius(lbl, sizeof lbl, 50, FLIGHT_UNITS_AVIATION);
    assert(strcmp(lbl, "50 nm") == 0);
    flights_fmt_radius(lbl, sizeof lbl, 27, FLIGHT_UNITS_METRIC);
    assert(strcmp(lbl, "50 km") == 0);
    flights_fmt_radius(lbl, sizeof lbl, 54, FLIGHT_UNITS_METRIC);
    assert(strcmp(lbl, "100 km") == 0);
    flights_fmt_radius(lbl, sizeof lbl, 108, FLIGHT_UNITS_METRIC);
    assert(strcmp(lbl, "200 km") == 0);
    flights_fmt_ring(lbl, sizeof lbl, 25, FLIGHT_UNITS_AVIATION);
    assert(strcmp(lbl, "12.5") == 0);
    flights_fmt_ring(lbl, sizeof lbl, 50, FLIGHT_UNITS_AVIATION);
    assert(strcmp(lbl, "25") == 0);
    flights_fmt_ring(lbl, sizeof lbl, 100, FLIGHT_UNITS_AVIATION);
    assert(strcmp(lbl, "50") == 0);
    flights_fmt_ring(lbl, sizeof lbl, 54, FLIGHT_UNITS_METRIC);
    assert(strcmp(lbl, "50") == 0);
    flights_fmt_ring(lbl, sizeof lbl, 108, FLIGHT_UNITS_METRIC);
    assert(strcmp(lbl, "100") == 0);
    flights_fmt_outer(lbl, sizeof lbl, 50, FLIGHT_UNITS_AVIATION);
    assert(strcmp(lbl, "50") == 0);
    flights_fmt_outer(lbl, sizeof lbl, 25, FLIGHT_UNITS_AVIATION);
    assert(strcmp(lbl, "25") == 0);
    flights_fmt_outer(lbl, sizeof lbl, 54, FLIGHT_UNITS_METRIC);
    assert(strcmp(lbl, "100") == 0);
    flights_fmt_outer(lbl, sizeof lbl, 108, FLIGHT_UNITS_METRIC);
    assert(strcmp(lbl, "200") == 0);
    assert(!flight_emergency(&(flight_t){.squawk = 1200}) && !flight_emergency(&(flight_t){}));
    assert(flight_emergency(&(flight_t){.squawk = 7700}) && flight_emergency(&(flight_t){.squawk = 7600}) &&
           flight_emergency(&(flight_t){.squawk = 7500}));

    /* ---- the numbers in each unit (14,200 ft, 372 kt, 9.2 nm, 2,100 ft/min) ---- */
    char u[24];
    flights_fmt_alt_u(u, sizeof u, 14200, FLIGHT_UNITS_AVIATION);
    assert(strcmp(u, "14,200") == 0);
    flights_fmt_alt_u(u, sizeof u, 14200, FLIGHT_UNITS_METRIC);
    assert(strcmp(u, "4,330") == 0);                       /* 4328 m, to the nearest 10 */
    flights_fmt_alt_u(u, sizeof u, 3200, FLIGHT_UNITS_METRIC);
    assert(strcmp(u, "980") == 0);
    flights_fmt_alt_u(u, sizeof u, 38000, FLIGHT_UNITS_METRIC);
    assert(strcmp(u, "11,580") == 0);
    flights_fmt_speed_u(u, sizeof u, 372, FLIGHT_UNITS_AVIATION);
    assert(strcmp(u, "372") == 0);
    flights_fmt_speed_u(u, sizeof u, 372, FLIGHT_UNITS_METRIC);
    assert(strcmp(u, "689") == 0);
    flights_fmt_dist_u(u, sizeof u, 92, FLIGHT_UNITS_AVIATION);
    assert(strcmp(u, "9.2") == 0);
    flights_fmt_dist_u(u, sizeof u, 92, FLIGHT_UNITS_METRIC);
    assert(strcmp(u, "17") == 0);                          /* 17.0 km */
    flights_fmt_dist_u(u, sizeof u, 12, FLIGHT_UNITS_METRIC);
    assert(strcmp(u, "2.2") == 0);                         /* 1.2 nm is 2.22 km */
    flights_fmt_dist_u(u, sizeof u, 50, FLIGHT_UNITS_METRIC);
    assert(strcmp(u, "9.3") == 0);                         /* 9.26 km stays one decimal */
    flights_fmt_dist_u(u, sizeof u, 54, FLIGHT_UNITS_METRIC);
    assert(strcmp(u, "10") == 0);                          /* 10.0 km: from 10 up it is whole */
    flights_fmt_vrate_u(u, sizeof u, 2100, FLIGHT_UNITS_AVIATION);
    assert(strcmp(u, "2,100") == 0);
    flights_fmt_vrate_u(u, sizeof u, 2100, FLIGHT_UNITS_METRIC);
    assert(strcmp(u, "10.7") == 0);
    flights_fmt_vrate_u(u, sizeof u, -1728, FLIGHT_UNITS_METRIC);
    assert(strcmp(u, "8.8") == 0);                         /* a magnitude: the arrow shows the direction */
    assert(strcmp(flights_unit_alt(0), "ft") == 0 && strcmp(flights_unit_alt(1), "m") == 0);
    assert(strcmp(flights_unit_speed(0), "kt") == 0 && strcmp(flights_unit_speed(1), "km/h") == 0);
    assert(strcmp(flights_unit_dist(0), "nm") == 0 && strcmp(flights_unit_dist(1), "km") == 0);
    assert(strcmp(flights_unit_vrate(0), "ft/min") == 0 && strcmp(flights_unit_vrate(1), "m/s") == 0);

    printf("flights ok\n");
    return 0;
}
