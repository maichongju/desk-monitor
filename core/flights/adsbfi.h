/* The adsb.fi point query: the URL and the reader of its reply. adsb.fi is a community ADS-B feed that
 * needs no key; `GET /api/v3/lat/{lat}/lon/{lon}/dist/{nm}` lists the aircraft within `nm` nautical miles of a point,
 * with their distance and bearing from it. Its terms (github.com/adsbfi/opendata): personal, non-commercial use, at most
 * one request a second, and a visible credit with its address. Pure C, no network: the fetch job (flights_fetch.h) calls
 * these. */
#ifndef ADSBFI_H
#define ADSBFI_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "flights/flights.h"

#ifdef __cplusplus
extern "C" {
#endif

constexpr size_t ADSBFI_URL_MAX = 128;
constexpr size_t ADSBFI_REPLY_MAX = 128 * 1024;   /* about 25 KB for 50 aircraft; a busy hub with more fields is larger */

/* What one reply gives for a plane. `f` has the position data and the registration; the airline, the full type
 * name and the route come from adsbdb later. `hex` is the 24-bit ICAO address, `type_code` the ICAO type ("B789"). */
typedef struct {
    char     hex[7];
    char     type_code[5];
    flight_t f;
} adsb_plane_t;

typedef enum : uint8_t {
    ADSB_OK,
    ADSB_BAD_JSON,    /* not JSON, or cut off */
    ADSB_API_ERROR    /* JSON, but not a list of aircraft */
} adsb_status_t;

/* The query for aircraft within `radius_nm` of a point. Returns the length, 0 when it does not fit. */
size_t adsbfi_url(char *buf, size_t cap, double lat, double lon, int radius_nm);

/* Header lines for every request: a plain, honest client name. */
const char *const *adsbfi_headers(void);

/* Reads a reply. Planes on the ground and planes without a position or an altitude are left out; the rest are
 * kept nearest first, at most `max`. `*count` is how many were stored. Heading is the ground track, else the
 * true or the magnetic heading, else -1. */
adsb_status_t adsbfi_parse(const char *text, size_t len, adsb_plane_t *out, size_t max, size_t *count);

#ifdef __cplusplus
}
#endif
#endif
