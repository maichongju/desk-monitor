#include "flights/adsbdb.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "base/json.h"
#include "place/place.h"

static size_t url_for(char *buf, size_t cap, const char *what, const char *key)
{
    if (key[0] == '\0') {
        return 0;
    }
    for (const char *c = key; *c; c++) {
        if (!isalnum((unsigned char)*c)) {
            return 0;
        }
    }
    int n = snprintf(buf, cap, "https://api.adsbdb.com/v0/%s/%s", what, key);
    return n > 0 && (size_t)n < cap ? (size_t)n : 0;
}

size_t adsbdb_url_callsign(char *buf, size_t cap, const char *callsign)
{
    return url_for(buf, cap, "callsign", callsign);
}

size_t adsbdb_url_aircraft(char *buf, size_t cap, const char *hex)
{
    return url_for(buf, cap, "aircraft", hex);
}

const char *const *adsbdb_headers(void)
{
    static const char *const headers[] = {"User-Agent: SmartDashboard/0.1", "Accept: application/json", nullptr};
    return headers;
}

/* A string member, folded to ASCII; an empty one when absent. */
static void str(json_t obj, const char *key, char *out, size_t cap)
{
    out[0] = '\0';
    if (json_str(json_get(obj, key), out, cap)) {
        place_fold_ascii(out);
    }
}

/* The reply's "response" member, or an absent value when it is a message such as "unknown callsign". */
static adsbdb_status_t response(const char *text, size_t len, json_t *out)
{
    while (len > 0 && isspace((unsigned char)text[len - 1])) {
        len--;
    }
    if (len == 0 || text[len - 1] != '}') {
        return ADSBDB_BAD_JSON;
    }
    json_t root = json_parse(text, len);
    if (!json_present(root) || root.p[0] != '{') {
        return ADSBDB_BAD_JSON;
    }
    json_t r = json_get(root, "response");
    if (!json_present(r)) {
        return ADSBDB_BAD_JSON;
    }
    *out = r;
    return r.p[0] == '{' ? ADSBDB_OK : ADSBDB_UNKNOWN;
}

adsbdb_status_t adsbdb_parse_route(const char *text, size_t len, adsbdb_route_t *out)
{
    memset(out, 0, sizeof *out);
    json_t r;
    adsbdb_status_t st = response(text, len, &r);
    if (st != ADSBDB_OK) {
        return st;
    }
    json_t route = json_get(r, "flightroute");
    if (!json_present(route)) {
        return ADSBDB_UNKNOWN;
    }
    str(json_get(route, "airline"), "name", out->airline, sizeof out->airline);
    json_t from = json_get(route, "origin"), to = json_get(route, "destination");
    str(from, "iata_code", out->from, sizeof out->from);
    str(to, "iata_code", out->to, sizeof out->to);
    if (out->from[0] == '\0' || out->to[0] == '\0') {   /* a route needs both ends */
        out->from[0] = out->to[0] = '\0';
    } else {
        str(from, "municipality", out->from_city, sizeof out->from_city);
        str(to, "municipality", out->to_city, sizeof out->to_city);
    }
    return ADSBDB_OK;
}

adsbdb_status_t adsbdb_parse_aircraft(const char *text, size_t len, adsbdb_aircraft_t *out)
{
    memset(out, 0, sizeof *out);
    json_t r;
    adsbdb_status_t st = response(text, len, &r);
    if (st != ADSBDB_OK) {
        return st;
    }
    json_t ac = json_get(r, "aircraft");
    if (!json_present(ac)) {
        return ADSBDB_UNKNOWN;
    }
    char maker[FLIGHT_NAME_MAX], type[FLIGHT_NAME_MAX];
    str(ac, "manufacturer", maker, sizeof maker);
    str(ac, "type", type, sizeof type);
    /* "787 9" is "787-9": a space between two digits becomes a hyphen; "737 MAX 8" keeps its spaces */
    for (size_t i = 1; type[i] != '\0'; i++) {
        if (type[i] == ' ' && isdigit((unsigned char)type[i - 1]) && isdigit((unsigned char)type[i + 1])) {
            type[i] = '-';
        }
    }
    snprintf(out->type, sizeof out->type, "%s%s%s", maker, maker[0] && type[0] ? " " : "", type);
    str(ac, "registered_owner", out->owner, sizeof out->owner);
    str(ac, "registration", out->reg, sizeof out->reg);
    return ADSBDB_OK;
}
