#define LOG_TAG "geocode"

#include "geocode.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "json.h"
#include "logger.h"

/* ---- request ---- */

size_t geocode_url(char *buf, size_t cap, const char *query)
{
    static const char PREFIX[] = "https://geocoding-api.open-meteo.com/v1/search?count=3&language=en&format=json&name=";
    if (query == nullptr) {
        return 0;
    }
    while (isspace((unsigned char)*query)) {
        query++;
    }
    size_t n = strlen(query);
    if (n > GEOCODE_QUERY_MAX) {
        n = GEOCODE_QUERY_MAX;
    }
    while (n > 0 && isspace((unsigned char)query[n - 1])) {
        n--;
    }
    if (n == 0 || cap < sizeof PREFIX) {
        return 0;
    }

    size_t at = sizeof PREFIX - 1;
    memcpy(buf, PREFIX, at);
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)query[i];
        bool plain = isalnum(c) && c < 0x80;
        plain = plain || c == '-' || c == '.' || c == '_' || c == '~';
        if (at + (plain ? 1 : 3) >= cap) {
            return 0;
        }
        if (plain) {
            buf[at++] = (char)c;
        } else {
            at += (size_t)snprintf(buf + at, cap - at, "%%%02X", c);
        }
    }
    buf[at] = '\0';
    return at;
}

/* ---- reply ---- */

static bool read_place(json_t item, place_info_t *out)
{
    memset(out, 0, sizeof *out);
    double lat, lon;
    if (!json_str(json_get(item, "name"), out->place.name, sizeof out->place.name) || out->place.name[0] == '\0' ||
        !json_num(json_get(item, "latitude"), &lat) || !json_num(json_get(item, "longitude"), &lon) ||
        !(fabs(lat) <= 90.0) || !(fabs(lon) <= 180.0)) {
        return false;
    }
    out->place.latitude = lat;
    out->place.longitude = lon;
    (void)json_str(json_get(item, "admin1"), out->region, sizeof out->region);
    (void)json_str(json_get(item, "country"), out->country, sizeof out->country);
    (void)json_str(json_get(item, "country_code"), out->country_code, sizeof out->country_code);
    return true;
}

geocode_status_t geocode_parse(const char *text, size_t len, place_info_t *out, size_t max, size_t *count)
{
    *count = 0;
    json_t root = json_parse(text, len);
    if (root.p == nullptr || root.p[0] != '{') {
        return GEOCODE_BAD_REPLY;
    }
    json_t err = json_get(root, "error");
    if (err.p != nullptr && err.n == 4 && strncmp(err.p, "true", 4) == 0) {
        return GEOCODE_BAD_REPLY;
    }
    json_t results = json_get(root, "results");
    size_t n = json_len(results);
    for (size_t i = 0; i < n && *count < max; i++) {
        if (read_place(json_at(results, i), &out[*count])) {
            (*count)++;
        }
    }
    return *count > 0 ? GEOCODE_OK : GEOCODE_NO_MATCH;
}

/* ---- search ---- */

void geocode_init(geocode_t *g, const hal_http_t *http)
{
    memset(g, 0, sizeof *g);
    g->http = http;
}

static bool collect(void *user, const void *data, size_t len)
{
    geocode_t *g = user;
    if (len > sizeof g->reply - g->len) {
        g->overflow = true;
        return false;
    }
    memcpy(g->reply + g->len, data, len);
    g->len += len;
    return true;
}

geocode_status_t geocode_search(geocode_t *g, const char *query, place_info_t *out, size_t max, size_t *count)
{
    *count = 0;
    char url[GEOCODE_URL_MAX];
    if (geocode_url(url, sizeof url, query) == 0) {
        return GEOCODE_BAD_QUERY;
    }
    g->len = 0;
    g->overflow = false;
    hal_http_req_t req = {.url = url, .timeout_ms = GEOCODE_HTTP_TIMEOUT_MS};
    hal_http_result_t res = g->http->get(g->http->ctx, &req, collect, g);
    if (res.err == HAL_HTTP_ERR_ABORTED && g->overflow) {
        LOG_W("reply too big");
        return GEOCODE_BAD_REPLY;
    }
    if (res.err != HAL_HTTP_OK) {
        LOG_W("search failed (error %d, status %d)", (int)res.err, res.status);
        return GEOCODE_NETWORK;
    }
    geocode_status_t st = geocode_parse(g->reply, g->len, out, max, count);
    if (st == GEOCODE_BAD_REPLY) {
        LOG_W("reply not usable (%zu bytes)", g->len);
    } else {
        LOG_I("%zu match(es)", *count);
    }
    return st;
}
