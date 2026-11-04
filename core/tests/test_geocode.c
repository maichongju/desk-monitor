#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "place/geocode.h"
#include "hal_sim.h"

/* ---- fake network: the next reply, or a failure ---- */

static struct {
    hal_http_result_t result;
    const char       *body;
    size_t            chunk;   /* bytes per sink call, 0 = all at once */
    int               calls;
    char              url[GEOCODE_URL_MAX + 64];
} net;

static hal_http_result_t fake_get(void *ctx, const hal_http_req_t *req, hal_http_sink_t sink, void *user)
{
    (void)ctx;
    net.calls++;
    snprintf(net.url, sizeof net.url, "%s", req->url);
    if (net.result.err == HAL_HTTP_OK) {
        size_t n = strlen(net.body), step = net.chunk ? net.chunk : n;
        for (size_t off = 0; off < n; off += step) {
            if (!sink(user, net.body + off, n - off < step ? n - off : step)) {
                return (hal_http_result_t){.err = HAL_HTTP_ERR_ABORTED};
            }
        }
    }
    return net.result;
}

/* A trimmed copy of the real reply for "Toronto" (extra fields stay, as the service sends them). */
static const char REPLY[] =
    "{\"results\":["
    "{\"id\":6167865,\"name\":\"Toronto\",\"latitude\":43.70643,\"longitude\":-79.39864,\"elevation\":161.0,"
    "\"country_code\":\"CA\",\"timezone\":\"America/Toronto\",\"country\":\"Canada\",\"admin1\":\"Ontario\"},"
    "{\"id\":5174095,\"name\":\"Toronto\",\"latitude\":40.46423,\"longitude\":-80.60091,\"country_code\":\"US\","
    "\"timezone\":\"America/New_York\",\"postcodes\":[\"43964\"],\"country\":\"United States\",\"admin1\":\"Ohio\","
    "\"admin2\":\"Jefferson\"},"
    "{\"id\":4280519,\"name\":\"Toronto\",\"latitude\":37.79893,\"longitude\":-95.94916,\"country_code\":\"US\","
    "\"country\":\"United States\",\"admin1\":\"Kansas\"}],\"generationtime_ms\":0.15}";

int main(void)
{
    /* the URL: trimmed, cut, percent-encoded, English names */
    char url[GEOCODE_URL_MAX];
    assert(geocode_url(url, sizeof url, "  Toronto ") > 0);
    assert(strstr(url, "https://geocoding-api.open-meteo.com/v1/search?") == url);
    assert(strstr(url, "language=en") && strstr(url, "count=3") && strcmp(strrchr(url, '=') + 1, "Toronto") == 0);
    assert(geocode_url(url, sizeof url, "New York") > 0 && strcmp(strrchr(url, '=') + 1, "New%20York") == 0);
    assert(geocode_url(url, sizeof url, "S\xC3\xA3o Paulo") > 0 && strcmp(strrchr(url, '=') + 1, "S%C3%A3o%20Paulo") == 0);
    assert(geocode_url(url, sizeof url, "a&b=c#d") > 0 && strcmp(strrchr(url, '=') + 1, "a%26b%3Dc%23d") == 0);
    assert(geocode_url(url, sizeof url, "") == 0 && geocode_url(url, sizeof url, "   ") == 0);
    assert(geocode_url(url, sizeof url, nullptr) == 0);
    char longq[200], worst[200];
    memset(longq, 'x', sizeof longq - 1);
    longq[sizeof longq - 1] = '\0';
    assert(geocode_url(url, sizeof url, longq) > 0 && strlen(strrchr(url, '=') + 1) == GEOCODE_QUERY_MAX);
    worst[0] = '\0';
    for (size_t i = 0; i < GEOCODE_QUERY_MAX; i++) {
        strcat(worst, "&");   /* every byte becomes three */
    }
    assert(geocode_url(url, sizeof url, worst) > 0 && strlen(url) < GEOCODE_URL_MAX);
    char tiny[20];
    assert(geocode_url(tiny, sizeof tiny, "Toronto") == 0);

    /* parsing */
    place_info_t r[GEOCODE_MAX_RESULTS];
    size_t n;
    assert(geocode_parse(REPLY, strlen(REPLY), r, GEOCODE_MAX_RESULTS, &n) == GEOCODE_OK && n == 3);
    assert(strcmp(r[0].place.name, "Toronto") == 0 && strcmp(r[0].region, "Ontario") == 0);
    assert(strcmp(r[0].country, "Canada") == 0 && strcmp(r[0].country_code, "CA") == 0);
    assert(r[0].place.latitude > 43.70 && r[0].place.longitude < -79.39);
    assert(strcmp(r[1].region, "Ohio") == 0 && strcmp(r[2].region, "Kansas") == 0);
    assert(geocode_parse(REPLY, strlen(REPLY), r, 2, &n) == GEOCODE_OK && n == 2);   /* room for two only */

    const char *none = "{\"generationtime_ms\":0.04}";
    assert(geocode_parse(none, strlen(none), r, 3, &n) == GEOCODE_NO_MATCH && n == 0);
    const char *empty = "{\"results\":[]}";
    assert(geocode_parse(empty, strlen(empty), r, 3, &n) == GEOCODE_NO_MATCH);
    const char *api_error = "{\"error\":true,\"reason\":\"limit\"}";
    assert(geocode_parse(api_error, strlen(api_error), r, 3, &n) == GEOCODE_BAD_REPLY);
    assert(geocode_parse("<html>captive portal</html>", 27, r, 3, &n) == GEOCODE_BAD_REPLY);
    assert(geocode_parse("", 0, r, 3, &n) == GEOCODE_BAD_REPLY);

    /* an entry without a name or usable coordinates is skipped, the rest are kept */
    const char *mixed = "{\"results\":[{\"latitude\":1,\"longitude\":2},{\"name\":\"Bad\",\"latitude\":95,\"longitude\":2},"
                        "{\"name\":\"NoCoords\"},{\"name\":\"Oslo\",\"latitude\":59.9,\"longitude\":10.7}]}";
    assert(geocode_parse(mixed, strlen(mixed), r, 3, &n) == GEOCODE_OK && n == 1 && strcmp(r[0].place.name, "Oslo") == 0);
    assert(r[0].region[0] == '\0' && r[0].country_code[0] == '\0');

    /* the search: a reply in small pieces */
    const hal_http_t http = {.get = fake_get};
    static geocode_t g;
    geocode_init(&g, &http);
    net.result = (hal_http_result_t){.err = HAL_HTTP_OK, .status = 200};
    net.body = REPLY;
    net.chunk = 29;
    assert(geocode_search(&g, "Toronto", r, GEOCODE_MAX_RESULTS, &n) == GEOCODE_OK && n == 3);
    assert(strstr(net.url, "name=Toronto"));

    /* nothing typed does not touch the network */
    net.calls = 0;
    assert(geocode_search(&g, "  ", r, GEOCODE_MAX_RESULTS, &n) == GEOCODE_BAD_QUERY && net.calls == 0 && n == 0);

    /* no match */
    net.body = none;
    assert(geocode_search(&g, "Zzzzqq", r, GEOCODE_MAX_RESULTS, &n) == GEOCODE_NO_MATCH && n == 0);

    /* connection problems are NETWORK so the UI keeps the typed text; bad replies are not */
    net.result = (hal_http_result_t){.err = HAL_HTTP_ERR_NETWORK};
    assert(geocode_search(&g, "Toronto", r, 3, &n) == GEOCODE_NETWORK && n == 0);
    net.result = (hal_http_result_t){.err = HAL_HTTP_ERR_TIMEOUT};
    assert(geocode_search(&g, "Toronto", r, 3, &n) == GEOCODE_NETWORK);
    net.result = (hal_http_result_t){.err = HAL_HTTP_ERR_STATUS, .status = 429};
    assert(geocode_search(&g, "Toronto", r, 3, &n) == GEOCODE_NETWORK);
    net.result = (hal_http_result_t){.err = HAL_HTTP_OK, .status = 200};
    net.body = "<html>captive portal</html>";
    assert(geocode_search(&g, "Toronto", r, 3, &n) == GEOCODE_BAD_REPLY);
    net.body = api_error;
    assert(geocode_search(&g, "Toronto", r, 3, &n) == GEOCODE_BAD_REPLY);
    static char huge[GEOCODE_REPLY_MAX + 100];
    memset(huge, ' ', sizeof huge - 1);
    net.body = huge;
    assert(geocode_search(&g, "Toronto", r, 3, &n) == GEOCODE_BAD_REPLY && g.overflow);

    /* accents become plain letters (the fonts are ASCII), other scripts are dropped */
    char fold[64];
    snprintf(fold, sizeof fold, "S\xC3\xA3o Paulo, Z\xC3\xBC" "rich, \xC5\x81\xC3\xB3" "d\xC5\xBA, Stra\xC3\x9F" "e, \xC3\x86on");
    place_fold_ascii(fold);
    assert(strcmp(fold, "Sao Paulo, Zurich, Lodz, Strasse, AEon") == 0);
    snprintf(fold, sizeof fold, "\xE4\xB8\xAD\xE6\x96\x87 Beijing \xC3");   /* CJK dropped, a cut sequence too */
    place_fold_ascii(fold);
    assert(strcmp(fold, " Beijing ") == 0);
    snprintf(fold, sizeof fold, "\xE6\x9D\xB1\xE4\xBA\xAC");
    place_fold_ascii(fold);
    assert(fold[0] == '\0');
    const char *foreign = "{\"results\":[{\"name\":\"\xE6\x9D\xB1\xE4\xBA\xAC\",\"latitude\":35.7,\"longitude\":139.7},"
                          "{\"name\":\"Montr\xC3\xA9" "al\",\"latitude\":45.5,\"longitude\":-73.6,\"admin1\":\"Qu\xC3\xA9" "bec\"}]}";
    assert(geocode_parse(foreign, strlen(foreign), r, 3, &n) == GEOCODE_OK && n == 1);   /* the name with no Latin letters is skipped */
    assert(strcmp(r[0].place.name, "Montreal") == 0 && strcmp(r[0].region, "Quebec") == 0);

    /* labels for the chips and the Settings line */
    char label[64];
    place_info_t toronto = {.place = {.name = "Toronto"}, .region = "Ontario", .country = "Canada"};
    assert(place_label(&toronto, label, sizeof label) == 24 && strcmp(label, "Toronto, Ontario, Canada") == 0);
    place_info_t oslo = {.place = {.name = "Oslo"}, .region = "Oslo", .country = "Norway"};
    assert(place_label(&oslo, label, sizeof label) > 0 && strcmp(label, "Oslo, Norway") == 0);
    place_info_t bare = {.place = {.name = "Paris"}};
    assert(place_label(&bare, label, sizeof label) == 5 && strcmp(label, "Paris") == 0);
    assert(place_label(&toronto, label, 18) == 16 && strcmp(label, "Toronto, Ontario") == 0);   /* cut at a comma */
    assert(place_label(&toronto, label, 5) == 0 && label[0] == '\0' && place_label(&toronto, label, 0) == 0);

    printf("test_geocode: ok\n");
    return 0;
}
