/* What the Flights page shows and how it reads: its state, which plane is the chosen one, where the planes stand on the
 * radar, which one a tap means, and the words. Pure C, no LVGL. */
#ifndef FLIGHTS_VIEW_H
#define FLIGHTS_VIEW_H

#include "base/rec.h"
#include "flights/flights.h"

#ifdef __cplusplus
extern "C" {
#endif

constexpr uint32_t FLIGHTS_WAIT_MS = 20'000;     /* grey shapes for so long, then the page says that no answer came */
constexpr uint32_t FLIGHTS_RETURN_MS = 60'000;   /* a chosen plane that is gone for longer is forgotten */
constexpr int      FLIGHTS_TAP_PX = 30;          /* a tap means a plane at most this far from it, */
constexpr int      FLIGHTS_STACK_PX = 14;        /* and planes closer together than this lie on top of each other */
constexpr int      FLIGHTS_LEVEL_FPM = 200;      /* up to this climb rate a plane flies level */

typedef enum : uint8_t {
    FLIGHTS_VIEW_LOADING,
    FLIGHTS_VIEW_READY,
    FLIGHTS_VIEW_OLD,
    FLIGHTS_VIEW_NO_WIFI,     /* from here on nothing was ever received */
    FLIGHTS_VIEW_NO_PLACE,    /* nobody knows where home is */
    FLIGHTS_VIEW_NO_ANSWER,
} flights_view_state_t;

/* `searching`: the place is looked up by itself, so a missing one may still come. `waited_ms`: since the page came on screen. */
flights_view_state_t flights_view_state(bool received, rec_freshness_t freshness, bool wifi_lost, bool have_place, bool searching,
                                        uint32_t waited_ms);

/* ---- the chosen plane ---- */

/* Nothing chosen (all zero): the page follows the closest plane. */
typedef struct {
    bool     active;
    uint32_t id;                           /* flight_t.id, 0 while only the callsign is known */
    char     callsign[FLIGHT_CALL_MAX];
    uint32_t seen_ms;                      /* when it was last in range */
} flights_choice_t;

void flights_choose(flights_choice_t *choice, const flight_t *f, uint32_t now_ms);
void flights_choose_callsign(flights_choice_t *choice, const char *callsign, uint32_t now_ms);   /* "" for the closest again */

/* The plane to show, -1 when there is none. A chosen plane stays while it is in range. While it is gone the closest one
 * stands in; when it is back within FLIGHTS_RETURN_MS it is the chosen one again, after that it is forgotten. */
int flights_chosen(flights_choice_t *choice, const flights_rec_t *rec, uint32_t now_ms);

/* ---- the radar ---- */

/* Where a plane stands, in pixels from the centre (x to the right, y down). `ring_px` is the radius of the outer ring; a
 * plane past it stands on it. */
void flights_radar_place(const flight_t *f, int radius_nm, int ring_px, int *x, int *y);

/* The plane that a tap at x, y (from the centre) means, or -1. Where planes lie on top of each other and the chosen one is
 * among them, every tap takes the next. */
int flights_radar_pick(const flights_rec_t *rec, int ring_px, int x, int y, int chosen);

/* ---- the words ---- */

const char *flights_name(const flight_t *f);         /* callsign, else registration, else "No callsign" */
const char *flights_about(const flight_t *f);        /* in the list, without a route: airline, else type, else "Route unknown" */
const char *flights_climb(const flight_t *f);        /* "Climbing", "Descending", "Level"; "" when it is not sent */
void flights_about_line(char *buf, size_t n, const flight_t *f);     /* "Air Canada, Boeing 777-300ER" */
void flights_route_line(char *buf, size_t n, const flight_t *f);     /* "Toronto to London", "Route unknown", "Emergency code 7700" */
void flights_where_line(char *buf, size_t n, const flight_t *f, bool closest);   /* "Closest, NE", "NE of home" */
void flights_heading_line(char *buf, size_t n, const flight_t *f);   /* "Heading NE"; "" when it is not sent */

/* A number with its unit; "--" when the plane did not send it. */
void flights_distance_text(char *buf, size_t n, const flight_t *f, int units);
void flights_altitude_text(char *buf, size_t n, const flight_t *f, int units);
void flights_speed_text(char *buf, size_t n, const flight_t *f, int units);

/* Old data in the title bar. Planes are old after seconds, so the age has seconds too: "Updated 45 s ago". */
void flights_old_note(char *buf, size_t n, uint32_t age_ms, bool no_wifi);

#ifdef __cplusplus
}
#endif
#endif
