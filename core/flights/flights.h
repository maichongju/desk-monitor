/* Aircraft around the home point as the Flights page shows them: the record kept in the store and the number
 * formatting by the rules of docs/mockups/flights.html. Pure C, no LVGL, no platform headers.
 *
 * Distances are tenths of a nautical mile, altitudes feet, speeds knots, headings and bearings whole degrees.
 * A heading the plane did not send is -1, and a plane whose route is unknown has an empty `from` and `to`. */
#ifndef FLIGHTS_H
#define FLIGHTS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

constexpr int FLIGHTS_MAX = 24;          /* the nearest ones are kept when more are in range */
constexpr int FLIGHT_CALL_MAX = 9;       /* callsign: eight characters and the terminator */
constexpr int FLIGHT_NAME_MAX = 24;      /* airline, aircraft type */
constexpr int FLIGHT_REG_MAX = 10;
constexpr int FLIGHT_CODE_MAX = 4;       /* IATA airport code: three letters and the terminator */
constexpr int FLIGHT_CITY_MAX = 20;
constexpr int FLIGHT_RADIUS_NM = 50;     /* the radar's outer ring until the radius becomes a setting */
constexpr uint32_t FLIGHTS_MAX_AGE_MS = 30'000;   /* the record is stale after this, offline after three times it */

typedef struct {
    char    callsign[FLIGHT_CALL_MAX];
    char    airline[FLIGHT_NAME_MAX];    /* the owner for a private aircraft */
    char    type[FLIGHT_NAME_MAX];       /* "Boeing 777-300ER" */
    char    reg[FLIGHT_REG_MAX];         /* "C-FIVQ" */
    char    from[FLIGHT_CODE_MAX], to[FLIGHT_CODE_MAX];
    char    from_city[FLIGHT_CITY_MAX], to_city[FLIGHT_CITY_MAX];
    int16_t dist_dnm;                    /* from home, tenths of a nautical mile */
    int16_t bearing;                     /* from home, degrees clockwise from north, 0..359 */
    int16_t heading;                     /* degrees, -1 = the plane sent none */
    int32_t alt_ft;
    int16_t speed_kt;
    int16_t vrate_fpm;                   /* climb rate, negative while descending */
    uint16_t squawk;                     /* transponder code: its four digits read as a decimal number (7700), 0 = none sent */
} flight_t;

/* STORE_FLIGHTS. Airborne planes only, nearest first. */
typedef struct {
    uint8_t  count;
    uint8_t  radius_nm;                  /* what the outer ring stands for */
    flight_t f[FLIGHTS_MAX];
} flights_rec_t;

/* True when the plane has a known route (both airport codes). */
[[nodiscard]] bool flight_has_route(const flight_t *f);

/* True when the plane squawks an emergency code: 7500, 7600 or 7700. The page shows that code in red beside the airline
 * name and draws the plane red on the radar. */
[[nodiscard]] bool flight_emergency(const flight_t *f);

/* Altitude with thousands separators: "3,200", "14,200", "38,000", "950". */
size_t flights_fmt_alt(char *buf, size_t cap, int32_t feet);

/* Distance in nautical miles, one decimal and no trailing ".0": "9.2", "12", "24.9". */
size_t flights_fmt_dist(char *buf, size_t cap, int32_t tenths);

/* Heading as three digits: "055", "270". "-" when unknown (negative). */
size_t flights_fmt_heading(char *buf, size_t cap, int32_t degrees);

/* Climb rate magnitude with its separator: "2,100". */
size_t flights_fmt_vrate(char *buf, size_t cap, int32_t fpm);

/* Eight-point compass name for a bearing or heading: "N", "NE", ... "NW". Wraps; negative gives "". */
const char *flights_compass(int32_t degrees);

/* ---- units and radius (Settings, Flights) ---- */

typedef enum : uint8_t { FLIGHT_UNITS_AVIATION = 0, FLIGHT_UNITS_METRIC } flight_units_t;

constexpr int FLIGHT_RADIUS_STEPS = 3;
constexpr int FLIGHT_RADIUS_DEFAULT_STEP = 1;

/* The circle for a radius step, in nautical miles (what the feed is asked for): 25, 50 or 100 for Aviation; for
 * Metric the steps are 50, 100 and 200 km, which come to 27, 54 and 108 nm. A step outside 0..2 counts as the
 * default one. */
int flights_radius_nm(int step, int units);

/* The same as the Settings row and the empty page say it: "50 nm" or "100 km". Metric rounds to 5 km. */
size_t flights_fmt_radius(char *buf, size_t cap, int radius_nm, int units);

/* The label of the inner ring, which is half the radius, as a bare number: "25" for 50 nm, "50" for 100 km. */
size_t flights_fmt_ring(char *buf, size_t cap, int radius_nm, int units);

/* The label of the outer ring, the radius itself as a bare number: "50" for 50 nm, "100" for 100 km. */
size_t flights_fmt_outer(char *buf, size_t cap, int radius_nm, int units);

/* Unit names: "ft" or "m", "kt" or "km/h", "nm" or "km", "ft/min" or "m/s". */
const char *flights_unit_alt(int units);
const char *flights_unit_speed(int units);
const char *flights_unit_dist(int units);
const char *flights_unit_vrate(int units);

/* The numbers in the chosen units (the record always holds feet, knots, tenths of nm and ft/min).
 * Metres to the nearest 10 ("4,330"); km/h whole ("689"); km whole from 10 up, else one decimal without a trailing
 * ".0" ("2.2", "17"); the climb rate magnitude in m/s with one decimal ("10.7"). Aviation gives the plain
 * functions above. */
size_t flights_fmt_alt_u(char *buf, size_t cap, int32_t feet, int units);
size_t flights_fmt_speed_u(char *buf, size_t cap, int32_t knots, int units);
size_t flights_fmt_dist_u(char *buf, size_t cap, int32_t tenths_nm, int units);
size_t flights_fmt_vrate_u(char *buf, size_t cap, int32_t fpm, int units);

#ifdef __cplusplus
}
#endif
#endif
