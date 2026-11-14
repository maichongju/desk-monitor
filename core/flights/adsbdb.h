/* adsbdb.com: a free lookup service, no key. A callsign gives the flight's route and airline, an aircraft's ICAO
 * address gives its type, registration and owner. The route is worked out from the callsign, so it is a best guess.
 * URLs and the readers of the two replies; pure C, no network. */
#ifndef ADSBDB_H
#define ADSBDB_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "flights/flights.h"

#ifdef __cplusplus
extern "C" {
#endif

constexpr size_t ADSBDB_URL_MAX = 96;

typedef struct {
    char airline[FLIGHT_NAME_MAX];
    char from[FLIGHT_CODE_MAX], to[FLIGHT_CODE_MAX];
    char from_city[FLIGHT_CITY_MAX], to_city[FLIGHT_CITY_MAX];
} adsbdb_route_t;

typedef struct {
    char type[FLIGHT_NAME_MAX];     /* "Boeing 787-9" */
    char owner[FLIGHT_NAME_MAX];    /* "Air Canada" */
    char reg[FLIGHT_REG_MAX];
} adsbdb_aircraft_t;

typedef enum : uint8_t {
    ADSBDB_OK,
    ADSBDB_UNKNOWN,    /* the service does not know it (a 404, or a reply that says so) */
    ADSBDB_BAD_JSON
} adsbdb_status_t;

/* False (0) when the callsign or the address holds anything but letters and digits, or does not fit. */
size_t adsbdb_url_callsign(char *buf, size_t cap, const char *callsign);
size_t adsbdb_url_aircraft(char *buf, size_t cap, const char *hex);

const char *const *adsbdb_headers(void);

/* A route has an airline and, when both airports are known, their IATA codes and city names. Text is folded to
 * ASCII for the built-in fonts. */
adsbdb_status_t adsbdb_parse_route(const char *text, size_t len, adsbdb_route_t *out);

/* The type name joins the manufacturer and the type, with a hyphen between two numbers ("Boeing 787-9"). */
adsbdb_status_t adsbdb_parse_aircraft(const char *text, size_t len, adsbdb_aircraft_t *out);

#ifdef __cplusplus
}
#endif
#endif
