#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "flights/adsblol.h"

/* Six aircraft shaped like real adsb.lol replies (extra members kept, as the service sends them):
 * 1 ACA854 climbing, with a track; 2 on the ground; 3 no callsign, registration only, no heading but a magnetic one;
 * 4 a private aircraft with no heading at all; 5 no position distance; 6 nearer than the first, true heading only. */
static const char REPLY[] =
    "{\"ac\":["
    "{\"hex\":\"c0123a\",\"type\":\"adsb_icao\",\"flight\":\"ACA854  \",\"r\":\"C-FIVQ\",\"t\":\"B77W\",\"alt_baro\":14200,"
    "\"alt_geom\":14500,\"gs\":372.4,\"track\":54.6,\"baro_rate\":2100,\"lat\":43.7,\"lon\":-79.9,\"dst\":9.24,\"dir\":299.6,"
    "\"squawk\":\"1234\",\"nav_modes\":[\"autopilot\",\"tcas\"]},"
    "{\"hex\":\"c02ed9\",\"flight\":\"ACA028  \",\"r\":\"C-FRTG\",\"t\":\"B789\",\"alt_baro\":\"ground\",\"gs\":12,\"dst\":3.0,\"dir\":280},"
    "{\"hex\":\"a1b2c3\",\"r\":\"N123AB\",\"alt_baro\":5200,\"gs\":230,\"mag_heading\":95.2,\"geom_rate\":-640,\"dst\":14.0,\"dir\":280},"
    "{\"hex\":\"c0aaaa\",\"flight\":\"CGLVK   \",\"r\":\"C-GLVK\",\"t\":\"C172\",\"alt_baro\":3200,\"gs\":98,\"dst\":12.0,\"dir\":215},"
    "{\"hex\":\"c0bbbb\",\"flight\":\"WJA2253 \",\"alt_baro\":36000,\"gs\":460,\"track\":270},"
    "{\"hex\":\"c0cccc\",\"flight\":\"FLE652  \",\"t\":\"B38M\",\"alt_baro\":6100,\"gs\":230,\"true_heading\":95.0,\"dst\":5.5,\"dir\":10}"
    "],\"msg\":\"No error\",\"now\":1,\"total\":6}";

int main(void)
{
    adsb_plane_t p[24];
    size_t n = 99;

    assert(adsblol_parse(REPLY, strlen(REPLY), p, 24, &n) == ADSB_OK);
    assert(n == 4);   /* the one on the ground and the one without a distance are left out */

    /* nearest first: FLE652 5.5, ACA854 9.2, CGLVK 12.0, N123AB 14.0 */
    assert(strcmp(p[0].f.callsign, "FLE652") == 0);
    assert(p[0].f.dist_dnm == 55 && p[0].f.bearing == 10);
    assert(p[0].f.heading == 95);                    /* the true heading, when there is no track */
    assert(strcmp(p[0].type_code, "B38M") == 0);

    assert(strcmp(p[1].f.callsign, "ACA854") == 0);  /* trailing spaces trimmed */
    assert(strcmp(p[1].hex, "C0123A") == 0);         /* upper case */
    assert(p[1].f.id == 0xC0123A);
    assert(p[1].f.dist_dnm == 92 && p[1].f.bearing == 300);
    assert(p[1].f.alt_ft == 14200 && p[1].f.speed_kt == 372);
    assert(p[1].f.heading == 55);                    /* the track wins */
    assert(p[1].f.vrate_fpm == 2100);
    assert(strcmp(p[1].f.reg, "C-FIVQ") == 0);

    assert(strcmp(p[2].f.callsign, "CGLVK") == 0);
    assert(p[2].f.heading == -1);                    /* no heading sent */
    assert(p[2].f.vrate_fpm == 0 && p[2].f.no_vrate);
    assert(!p[1].f.no_vrate && !p[1].f.no_speed);

    assert(strcmp(p[3].f.callsign, "N123AB") == 0);  /* no callsign: the registration stands in */
    assert(p[3].f.heading == 95);                    /* the magnetic heading as a last resort */
    assert(p[3].f.vrate_fpm == -640);                /* the geometric rate when there is no barometric one */

    /* the squawk: read when it is four digits of 0 to 7, else 0 */
    assert(p[1].f.squawk == 1234);
    assert(p[0].f.squawk == 0 && p[2].f.squawk == 0);
    static const char SQ[] =
        "{\"ac\":["
        "{\"hex\":\"c01\",\"flight\":\"A1\",\"alt_baro\":5000,\"dst\":1.0,\"dir\":10,\"squawk\":\"7700\"},"
        "{\"hex\":\"c02\",\"flight\":\"A2\",\"alt_baro\":5000,\"dst\":2.0,\"dir\":10,\"squawk\":\"7600\"},"
        "{\"hex\":\"c03\",\"flight\":\"A3\",\"alt_baro\":5000,\"dst\":3.0,\"dir\":10,\"squawk\":\"7500\"},"
        "{\"hex\":\"c04\",\"flight\":\"A4\",\"alt_baro\":5000,\"dst\":4.0,\"dir\":10,\"squawk\":\"7800\"},"
        "{\"hex\":\"c05\",\"flight\":\"A5\",\"alt_baro\":5000,\"dst\":5.0,\"dir\":10,\"squawk\":\"77\"},"
        "{\"hex\":\"c06\",\"flight\":\"A6\",\"alt_baro\":5000,\"dst\":6.0,\"dir\":10,\"squawk\":\"0000\"}"
        "],\"total\":6}";
    assert(adsblol_parse(SQ, strlen(SQ), p, 24, &n) == ADSB_OK && n == 6);
    assert(p[0].f.squawk == 7700 && flight_emergency(&p[0].f));
    assert(p[1].f.squawk == 7600 && flight_emergency(&p[1].f));
    assert(p[2].f.squawk == 7500 && flight_emergency(&p[2].f));
    assert(p[3].f.squawk == 0 && !flight_emergency(&p[3].f));   /* 7800 holds an 8: not an octal code */
    assert(p[0].f.no_speed && p[0].f.speed_kt == 0);             /* no speed sent */
    assert(p[4].f.squawk == 0);                                  /* too short */
    assert(p[5].f.squawk == 0 && !flight_emergency(&p[5].f));

    /* only the nearest `max` are kept, still in order */
    assert(adsblol_parse(REPLY, strlen(REPLY), p, 2, &n) == ADSB_OK);
    assert(n == 2);
    assert(strcmp(p[0].f.callsign, "FLE652") == 0 && strcmp(p[1].f.callsign, "ACA854") == 0);
    assert(adsblol_parse(REPLY, strlen(REPLY), p, 1, &n) == ADSB_OK && n == 1);

    /* an empty list is fine */
    static const char NONE[] = "{\"ac\":[],\"msg\":\"No error\",\"total\":0}";
    assert(adsblol_parse(NONE, strlen(NONE), p, 24, &n) == ADSB_OK && n == 0);

    /* not an aircraft list, and a reply cut off halfway */
    static const char ERR[] = "{\"error\": \"Please contact us\"}";
    assert(adsblol_parse(ERR, strlen(ERR), p, 24, &n) == ADSB_API_ERROR);
    assert(adsblol_parse(REPLY, strlen(REPLY) / 2, p, 24, &n) == ADSB_BAD_JSON);
    assert(adsblol_parse("", 0, p, 24, &n) == ADSB_BAD_JSON);
    assert(adsblol_parse("<html>", 6, p, 24, &n) == ADSB_BAD_JSON);

    /* the query */
    char url[ADSBLOL_URL_MAX];
    assert(adsblol_url(url, sizeof url, 43.7001, -79.4163, 50) > 0);
    assert(strcmp(url, "https://api.adsb.lol/v2/point/43.7001/-79.4163/50") == 0);
    assert(adsblol_url(url, 20, 43.7001, -79.4163, 50) == 0);   /* does not fit */

    /* an honest client name, not a browser's */
    assert(strncmp(adsblol_headers()[0], "User-Agent: SmartDashboard", 26) == 0);
    assert(strstr(adsblol_headers()[0], "Mozilla") == nullptr);

    printf("adsblol ok\n");
    return 0;
}
