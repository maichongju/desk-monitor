#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "flights/adsbdb.h"

/* The replies of adsbdb.com as it sent them on 2026-11-13, trimmed of nothing. */
static const char ROUTE[] =
    "{\"response\":{\"flightroute\":{\"callsign\":\"ACA854\",\"callsign_icao\":\"ACA854\",\"callsign_iata\":\"AC854\","
    "\"airline\":{\"name\":\"Air Canada\",\"icao\":\"ACA\",\"iata\":\"AC\",\"country\":\"Canada\",\"country_iso\":\"CA\","
    "\"callsign\":\"AIR CANADA\"},\"origin\":{\"country_iso_name\":\"CA\",\"country_name\":\"Canada\",\"elevation\":569,"
    "\"iata_code\":\"YYZ\",\"icao_code\":\"CYYZ\",\"latitude\":43.6772,\"longitude\":-79.6306,\"municipality\":\"Toronto\","
    "\"name\":\"Lester B. Pearson International Airport\"},\"destination\":{\"country_iso_name\":\"GB\","
    "\"country_name\":\"United Kingdom\",\"elevation\":83,\"iata_code\":\"LHR\",\"icao_code\":\"EGLL\",\"latitude\":51.4706,"
    "\"longitude\":-0.46194,\"municipality\":\"London\",\"name\":\"London Heathrow Airport\"}}}}";

static const char UNKNOWN_CALLSIGN[] = "{\"response\":\"unknown callsign\"}";

static const char AIRCRAFT[] =
    "{\"response\":{\"aircraft\":{\"type\":\"787 9\",\"icao_type\":\"B789\",\"manufacturer\":\"Boeing\",\"mode_s\":\"C02ED9\","
    "\"registration\":\"C-FRTG\",\"registered_owner_country_iso_name\":\"CA\",\"registered_owner_country_name\":\"Canada\","
    "\"registered_owner_operator_flag_code\":\"ACA\",\"registered_owner\":\"Air Canada\","
    "\"url_photo\":\"https://image.airport-data.com/aircraft/001636155.jpg\"}}}";

static const char UNKNOWN_AIRCRAFT[] = "{\"response\":\"unknown aircraft\"}";

static adsbdb_aircraft_t ac_of(const char *json)
{
    adsbdb_aircraft_t a;
    assert(adsbdb_parse_aircraft(json, strlen(json), &a) == ADSBDB_OK);
    return a;
}

int main(void)
{
    adsbdb_route_t r;
    assert(adsbdb_parse_route(ROUTE, strlen(ROUTE), &r) == ADSBDB_OK);
    assert(strcmp(r.airline, "Air Canada") == 0);
    assert(strcmp(r.from, "YYZ") == 0 && strcmp(r.to, "LHR") == 0);
    assert(strcmp(r.from_city, "Toronto") == 0 && strcmp(r.to_city, "London") == 0);

    assert(adsbdb_parse_route(UNKNOWN_CALLSIGN, strlen(UNKNOWN_CALLSIGN), &r) == ADSBDB_UNKNOWN);
    assert(r.airline[0] == '\0' && r.from[0] == '\0');
    assert(adsbdb_parse_route(ROUTE, strlen(ROUTE) / 2, &r) == ADSBDB_BAD_JSON);
    assert(adsbdb_parse_route("", 0, &r) == ADSBDB_BAD_JSON);

    /* an airline without airports names the airline and has no route */
    static const char NO_AIRPORTS[] = "{\"response\":{\"flightroute\":{\"airline\":{\"name\":\"WestJet\"}}}}";
    assert(adsbdb_parse_route(NO_AIRPORTS, strlen(NO_AIRPORTS), &r) == ADSBDB_OK);
    assert(strcmp(r.airline, "WestJet") == 0 && r.from[0] == '\0' && r.to[0] == '\0');

    /* accented names are folded to plain letters for the built-in fonts */
    static const char ACCENTS[] = "{\"response\":{\"flightroute\":{\"airline\":{\"name\":\"Air France\"},"
                                  "\"origin\":{\"iata_code\":\"MEX\",\"municipality\":\"M\xC3\xA9xico\"},"
                                  "\"destination\":{\"iata_code\":\"ZRH\",\"municipality\":\"Z\xC3\xBCrich\"}}}}";
    assert(adsbdb_parse_route(ACCENTS, strlen(ACCENTS), &r) == ADSBDB_OK);
    assert(strcmp(r.from_city, "Mexico") == 0 && strcmp(r.to_city, "Zurich") == 0);

    adsbdb_aircraft_t a = ac_of(AIRCRAFT);
    assert(strcmp(a.type, "Boeing 787-9") == 0);        /* "787 9" becomes "787-9" */
    assert(strcmp(a.owner, "Air Canada") == 0);
    assert(strcmp(a.reg, "C-FRTG") == 0);
    assert(adsbdb_parse_aircraft(UNKNOWN_AIRCRAFT, strlen(UNKNOWN_AIRCRAFT), &a) == ADSBDB_UNKNOWN);

    static const char MAX8[] = "{\"response\":{\"aircraft\":{\"type\":\"737 MAX 8\",\"manufacturer\":\"Boeing\"}}}";
    assert(strcmp(ac_of(MAX8).type, "Boeing 737 MAX 8") == 0);   /* a space before a letter stays */
    static const char A350[] = "{\"response\":{\"aircraft\":{\"type\":\"A350 1000\",\"manufacturer\":\"Airbus\"}}}";
    assert(strcmp(ac_of(A350).type, "Airbus A350-1000") == 0);
    static const char NO_MAKER[] = "{\"response\":{\"aircraft\":{\"type\":\"172S\"}}}";
    assert(strcmp(ac_of(NO_MAKER).type, "172S") == 0);          /* no stray leading space */

    /* the URLs take letters and digits only */
    char url[ADSBDB_URL_MAX];
    assert(adsbdb_url_callsign(url, sizeof url, "ACA854") > 0);
    assert(strcmp(url, "https://api.adsbdb.com/v0/callsign/ACA854") == 0);
    assert(adsbdb_url_aircraft(url, sizeof url, "C02ED9") > 0);
    assert(strcmp(url, "https://api.adsbdb.com/v0/aircraft/C02ED9") == 0);
    assert(adsbdb_url_callsign(url, sizeof url, "") == 0);
    assert(adsbdb_url_callsign(url, sizeof url, "AC/854") == 0);
    assert(adsbdb_url_callsign(url, sizeof url, "ACA 854") == 0);
    assert(adsbdb_url_aircraft(url, sizeof url, "../x") == 0);
    assert(adsbdb_url_callsign(url, 24, "ACA854") == 0);        /* does not fit */

    assert(strncmp(adsbdb_headers()[0], "User-Agent: SmartDashboard", 26) == 0);
    assert(strstr(adsbdb_headers()[0], "Mozilla") == nullptr);

    printf("adsbdb ok\n");
    return 0;
}
