#include "flights/flights_view.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "clockfmt.h"

flights_view_state_t flights_view_state(bool received, rec_freshness_t freshness, bool wifi_lost, bool have_place, bool searching,
                                        uint32_t waited_ms)
{
    if (received) {
        return freshness == REC_FRESH ? FLIGHTS_VIEW_READY : FLIGHTS_VIEW_OLD;
    }
    if (wifi_lost) {
        return FLIGHTS_VIEW_NO_WIFI;
    }
    if (!have_place && !searching) {
        return FLIGHTS_VIEW_NO_PLACE;
    }
    if (waited_ms < FLIGHTS_WAIT_MS) {
        return FLIGHTS_VIEW_LOADING;
    }
    return have_place ? FLIGHTS_VIEW_NO_ANSWER : FLIGHTS_VIEW_NO_PLACE;
}

/* ---- the chosen plane ---- */

void flights_choose(flights_choice_t *choice, const flight_t *f, uint32_t now_ms)
{
    *choice = (flights_choice_t){.active = true, .id = f->id, .seen_ms = now_ms};
    snprintf(choice->callsign, sizeof choice->callsign, "%s", f->callsign);
}

void flights_choose_callsign(flights_choice_t *choice, const char *callsign, uint32_t now_ms)
{
    *choice = (flights_choice_t){.active = callsign[0] != '\0', .seen_ms = now_ms};
    snprintf(choice->callsign, sizeof choice->callsign, "%s", callsign);
}

/* The address of the aircraft decides: a callsign can arrive later than the plane, and two planes can send the same one. */
static bool is_chosen(const flights_choice_t *choice, const flight_t *f)
{
    return choice->id != 0 ? f->id == choice->id : strcmp(f->callsign, choice->callsign) == 0;
}

int flights_chosen(flights_choice_t *choice, const flights_rec_t *rec, uint32_t now_ms)
{
    int nearest = rec->count > 0 ? 0 : -1;
    if (!choice->active) {
        return nearest;
    }
    for (int i = 0; i < rec->count; i++) {
        if (is_chosen(choice, &rec->f[i])) {
            choice->id = rec->f[i].id;
            choice->seen_ms = now_ms;
            return i;
        }
    }
    if (now_ms - choice->seen_ms > FLIGHTS_RETURN_MS) {
        *choice = (flights_choice_t){};
    }
    return nearest;
}

/* ---- the radar ---- */

void flights_radar_place(const flight_t *f, int radius_nm, int ring_px, int *x, int *y)
{
    float share = radius_nm > 0 ? (float)f->dist_dnm / 10.0f / (float)radius_nm : 1.0f;
    float way = fminf(share, 1.0f) * (float)ring_px, turn = (float)f->bearing * 0.01745329f;
    *x = (int)lroundf(way * sinf(turn));
    *y = (int)lroundf(-way * cosf(turn));
}

static int distance2(int ax, int ay, int bx, int by)
{
    return (ax - bx) * (ax - bx) + (ay - by) * (ay - by);
}

int flights_radar_pick(const flights_rec_t *rec, int ring_px, int x, int y, int chosen)
{
    int radius_nm = rec->radius_nm != 0 ? rec->radius_nm : FLIGHT_RADIUS_NM;
    int px[FLIGHTS_MAX], py[FLIGHTS_MAX], best = -1, best2 = FLIGHTS_TAP_PX * FLIGHTS_TAP_PX;
    for (int i = 0; i < rec->count; i++) {
        flights_radar_place(&rec->f[i], radius_nm, ring_px, &px[i], &py[i]);
        int d2 = distance2(px[i], py[i], x, y);
        if (d2 < best2 || (best < 0 && d2 == best2)) {
            best = i;
            best2 = d2;
        }
    }
    if (best < 0 || chosen < 0 || chosen >= rec->count) {
        return best;
    }
    constexpr int STACK2 = FLIGHTS_STACK_PX * FLIGHTS_STACK_PX;
    if (distance2(px[chosen], py[chosen], px[best], py[best]) >= STACK2) {
        return best;
    }
    for (int step = 1; step < rec->count; step++) {
        int i = (chosen + step) % rec->count;
        if (distance2(px[i], py[i], px[best], py[best]) < STACK2) {
            return i;
        }
    }
    return best;
}

/* ---- the words ---- */

const char *flights_name(const flight_t *f)
{
    return f->callsign[0] != '\0' ? f->callsign : f->reg[0] != '\0' ? f->reg : "No callsign";
}

const char *flights_about(const flight_t *f)
{
    return f->airline[0] != '\0' ? f->airline : f->type[0] != '\0' ? f->type : "Route unknown";
}

const char *flights_climb(const flight_t *f)
{
    if (f->no_vrate) {
        return "";
    }
    return f->vrate_fpm > FLIGHTS_LEVEL_FPM ? "Climbing" : f->vrate_fpm < -FLIGHTS_LEVEL_FPM ? "Descending" : "Level";
}

void flights_about_line(char *buf, size_t n, const flight_t *f)
{
    bool both = f->airline[0] != '\0' && f->type[0] != '\0';
    snprintf(buf, n, "%s%s%s", f->airline, both ? ", " : "", f->type);
    if (buf[0] == '\0') {
        snprintf(buf, n, "No airline or type found");
    }
}

void flights_route_line(char *buf, size_t n, const flight_t *f)
{
    if (flight_emergency(f)) {
        snprintf(buf, n, "Emergency code %u", (unsigned)f->squawk);
    } else if (flight_has_route(f)) {
        snprintf(buf, n, "%s to %s", f->from_city[0] != '\0' ? f->from_city : f->from, f->to_city[0] != '\0' ? f->to_city : f->to);
    } else {
        snprintf(buf, n, "Route unknown");
    }
}

void flights_where_line(char *buf, size_t n, const flight_t *f, bool closest)
{
    snprintf(buf, n, closest ? "Closest, %s" : "%s of home", flights_compass(f->bearing));
}

void flights_heading_line(char *buf, size_t n, const flight_t *f)
{
    snprintf(buf, n, f->heading >= 0 ? "Heading %s" : "%s", flights_compass(f->heading));
}

void flights_distance_text(char *buf, size_t n, const flight_t *f, int units)
{
    char number[16];
    flights_fmt_dist_u(number, sizeof number, f->dist_dnm, units);
    snprintf(buf, n, "%s %s", number, flights_unit_dist(units));
}

void flights_altitude_text(char *buf, size_t n, const flight_t *f, int units)
{
    char number[16];
    flights_fmt_alt_u(number, sizeof number, f->alt_ft, units);
    snprintf(buf, n, "%s %s", number, flights_unit_alt(units));
}

void flights_speed_text(char *buf, size_t n, const flight_t *f, int units)
{
    char number[16];
    flights_fmt_speed_u(number, sizeof number, f->speed_kt, units);
    snprintf(buf, n, f->no_speed ? "--" : "%s %s", number, flights_unit_speed(units));
}

void flights_old_note(char *buf, size_t n, uint32_t age_ms, bool no_wifi)
{
    if (age_ms >= 60'000) {
        clockfmt_old_note(buf, n, age_ms, no_wifi);
    } else {
        snprintf(buf, n, no_wifi ? "No Wi-Fi, %u s" : "Updated %u s ago", (unsigned)(age_ms / 1000));
    }
}
