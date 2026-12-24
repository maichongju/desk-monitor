#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "flights/flights_view.h"

static void is(const char *got, const char *want)
{
    if (strcmp(got, want) != 0) {
        fprintf(stderr, "got '%s', want '%s'\n", got, want);
    }
    assert(strcmp(got, want) == 0);
}

static void test_the_state(void)
{
    assert(flights_view_state(true, REC_FRESH, false, true, false, 0) == FLIGHTS_VIEW_READY);
    assert(flights_view_state(true, REC_FRESH, true, false, false, 0) == FLIGHTS_VIEW_READY);   /* what came is shown */
    assert(flights_view_state(true, REC_STALE, false, true, false, 0) == FLIGHTS_VIEW_OLD);
    assert(flights_view_state(true, REC_OFFLINE, true, true, false, 0) == FLIGHTS_VIEW_OLD);
    assert(flights_view_state(false, REC_OFFLINE, false, true, false, FLIGHTS_WAIT_MS - 1) == FLIGHTS_VIEW_LOADING);
    assert(flights_view_state(false, REC_OFFLINE, false, true, false, FLIGHTS_WAIT_MS) == FLIGHTS_VIEW_NO_ANSWER);
    assert(flights_view_state(false, REC_OFFLINE, true, false, false, FLIGHTS_WAIT_MS) == FLIGHTS_VIEW_NO_WIFI);
    /* without a place: at once when it is set by hand, after the wait when it is being looked up */
    assert(flights_view_state(false, REC_OFFLINE, false, false, false, 0) == FLIGHTS_VIEW_NO_PLACE);
    assert(flights_view_state(false, REC_OFFLINE, false, false, true, 0) == FLIGHTS_VIEW_LOADING);
    assert(flights_view_state(false, REC_OFFLINE, false, false, true, FLIGHTS_WAIT_MS) == FLIGHTS_VIEW_NO_PLACE);
}

static flights_rec_t three(void)
{
    return (flights_rec_t){.count = 3, .radius_nm = 50, .f = {{.id = 1, .callsign = "AAA"}, {.id = 2, .callsign = "BBB"},
                                                              {.id = 3, .callsign = "CCC"}}};
}

static void test_the_choice(void)
{
    flights_rec_t rec = three(), without = three(), none = {};
    without.count = 2;   /* CCC left */
    flights_choice_t c = {};
    assert(flights_chosen(&c, &none, 0) == -1);
    assert(flights_chosen(&c, &rec, 0) == 0);

    flights_choose(&c, &rec.f[2], 1000);
    assert(flights_chosen(&c, &rec, 1000) == 2);
    /* another one comes closer: the choice stays with its plane */
    flights_rec_t moved = {.count = 3, .f = {rec.f[2], rec.f[0], rec.f[1]}};
    assert(flights_chosen(&c, &moved, 2000) == 0);
    /* it leaves, the closest stands in, and it is back in time */
    assert(flights_chosen(&c, &without, 3000) == 0);
    assert(flights_chosen(&c, &none, 3500) == -1);
    assert(flights_chosen(&c, &rec, 2000 + FLIGHTS_RETURN_MS) == 2);
    /* gone for too long: forgotten, also when it comes back */
    assert(flights_chosen(&c, &without, 2000 + 2 * FLIGHTS_RETURN_MS) == 0 && c.active);
    assert(flights_chosen(&c, &without, 2001 + 2 * FLIGHTS_RETURN_MS) == 0 && !c.active);
    assert(flights_chosen(&c, &rec, 2001 + 2 * FLIGHTS_RETURN_MS) == 0);
    /* found after a long time in which nobody asked: still the same plane */
    flights_choose(&c, &rec.f[1], 0);
    assert(flights_chosen(&c, &rec, 10 * FLIGHTS_RETURN_MS) == 1);

    /* its callsign arrives later, or another plane sends the same one: the aircraft decides */
    snprintf(rec.f[1].callsign, sizeof rec.f[1].callsign, "NEW1");
    snprintf(rec.f[0].callsign, sizeof rec.f[0].callsign, "BBB");
    assert(flights_chosen(&c, &rec, 10 * FLIGHTS_RETURN_MS) == 1);

    /* by callsign, before the planes are known; an aircraft without an address keeps to its callsign */
    flights_choose_callsign(&c, "CCC", 0);
    assert(flights_chosen(&c, &none, 0) == -1);
    assert(flights_chosen(&c, &rec, 10) == 2 && c.id == 3);
    flights_choose_callsign(&c, "", 0);
    assert(!c.active && flights_chosen(&c, &rec, 0) == 0);
    flights_rec_t plain = {.count = 2, .f = {{.callsign = "X1"}, {.callsign = "X2"}}};
    flights_choose(&c, &plain.f[1], 0);
    assert(flights_chosen(&c, &plain, 0) == 1);
}

static void at(int dnm, int bearing, int want_x, int want_y)
{
    int x, y;
    flights_radar_place(&(flight_t){.dist_dnm = (int16_t)dnm, .bearing = (int16_t)bearing}, 50, 170, &x, &y);
    if (x != want_x || y != want_y) {
        fprintf(stderr, "%d at %d: got %d, %d\n", dnm, bearing, x, y);
    }
    assert(x == want_x && y == want_y);
}

static void test_the_radar(void)
{
    at(0, 90, 0, 0);
    at(250, 0, 0, -85);
    at(250, 90, 85, 0);
    at(500, 180, 0, 170);
    at(500, 270, -170, 0);
    at(900, 90, 170, 0);   /* past the ring: on it */
    int x, y;
    flights_radar_place(&(flight_t){.dist_dnm = 10}, 0, 170, &x, &y);
    assert(x == 0 && y == -170);

    /* 0 at the top, 1 and 2 on top of each other at the right, 3 close to them, but not on them */
    flights_rec_t rec = {.count = 4, .radius_nm = 50, .f = {{.dist_dnm = 250}, {.dist_dnm = 250, .bearing = 90},
                                                            {.dist_dnm = 256, .bearing = 91}, {.dist_dnm = 310, .bearing = 90}}};
    assert(flights_radar_pick(&rec, 170, 2, -80, -1) == 0);
    assert(flights_radar_pick(&rec, 170, 0, 0, 0) == -1);
    assert(flights_radar_pick(&rec, 170, 0, -85 + FLIGHTS_TAP_PX, 0) == 0);
    assert(flights_radar_pick(&rec, 170, 0, -84 + FLIGHTS_TAP_PX, 0) == -1);
    assert(flights_radar_pick(&rec, 170, 85, 0, 0) == 1);
    assert(flights_radar_pick(&rec, 170, 85, 0, 1) == 2);   /* the next of the two, */
    assert(flights_radar_pick(&rec, 170, 85, 0, 2) == 1);   /* and round again */
    assert(flights_radar_pick(&rec, 170, 85, 0, 3) == 1);
    assert(flights_radar_pick(&rec, 170, 107, 0, 1) == 3);
    assert(flights_radar_pick(&rec, 170, 107, 0, 3) == 3);  /* it stands alone */
    flights_rec_t none = {};
    assert(flights_radar_pick(&none, 170, 0, 0, -1) == -1);
}

static void test_the_words(void)
{
    char b[64];
    flight_t f = {.callsign = "ACA854", .airline = "Air Canada", .type = "Boeing 777-300ER", .reg = "C-FIVQ", .from = "YYZ", .to = "LHR",
                  .from_city = "Toronto", .to_city = "London", .dist_dnm = 92, .bearing = 52, .heading = 58, .alt_ft = 14200,
                  .speed_kt = 372, .vrate_fpm = 2100};
    is(flights_name(&f), "ACA854");
    is(flights_about(&f), "Air Canada");
    is(flights_climb(&f), "Climbing");
    flights_about_line(b, sizeof b, &f);
    is(b, "Air Canada, Boeing 777-300ER");
    flights_route_line(b, sizeof b, &f);
    is(b, "Toronto to London");
    flights_where_line(b, sizeof b, &f, true);
    is(b, "Closest, NE");
    flights_where_line(b, sizeof b, &f, false);
    is(b, "NE of home");
    flights_heading_line(b, sizeof b, &f);
    is(b, "Heading NE");
    flights_distance_text(b, sizeof b, &f, FLIGHT_UNITS_AVIATION);
    is(b, "9.2 nm");
    flights_distance_text(b, sizeof b, &f, FLIGHT_UNITS_METRIC);
    is(b, "17 km");
    flights_altitude_text(b, sizeof b, &f, FLIGHT_UNITS_AVIATION);
    is(b, "14,200 ft");
    flights_altitude_text(b, sizeof b, &f, FLIGHT_UNITS_METRIC);
    is(b, "4,330 m");
    flights_speed_text(b, sizeof b, &f, FLIGHT_UNITS_AVIATION);
    is(b, "372 kt");
    flights_speed_text(b, sizeof b, &f, FLIGHT_UNITS_METRIC);
    is(b, "689 km/h");

    f.vrate_fpm = -201;
    is(flights_climb(&f), "Descending");
    f.vrate_fpm = -200;
    is(flights_climb(&f), "Level");
    f.to_city[0] = '\0';
    flights_route_line(b, sizeof b, &f);
    is(b, "Toronto to LHR");
    f.squawk = 7700;
    flights_route_line(b, sizeof b, &f);
    is(b, "Emergency code 7700");

    flight_t bare = {.heading = -1, .no_speed = true, .no_vrate = true, .reg = "C-GLVK"};
    is(flights_name(&bare), "C-GLVK");
    bare.reg[0] = '\0';
    is(flights_name(&bare), "No callsign");
    is(flights_about(&bare), "Route unknown");
    is(flights_climb(&bare), "");
    flights_about_line(b, sizeof b, &bare);
    is(b, "No airline or type found");
    flights_route_line(b, sizeof b, &bare);
    is(b, "Route unknown");
    flights_heading_line(b, sizeof b, &bare);
    is(b, "");
    flights_speed_text(b, sizeof b, &bare, FLIGHT_UNITS_AVIATION);
    is(b, "--");
    snprintf(bare.type, sizeof bare.type, "Cessna 172");
    is(flights_about(&bare), "Cessna 172");
    flights_about_line(b, sizeof b, &bare);
    is(b, "Cessna 172");

    flights_old_note(b, sizeof b, 45'900, false);
    is(b, "Updated 45 s ago");
    flights_old_note(b, sizeof b, 8'000, true);
    is(b, "No Wi-Fi, 8 s");
    flights_old_note(b, sizeof b, 180'000, false);
    is(b, "Updated 3 min ago");
}

int main(void)
{
    test_the_state();
    test_the_choice();
    test_the_radar();
    test_the_words();
    printf("flights view ok\n");
    return 0;
}
