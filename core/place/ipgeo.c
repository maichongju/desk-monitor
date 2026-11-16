#define LOG_TAG "ipgeo"

#include "place/ipgeo.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "base/json.h"
#include "base/logger.h"
#include "base/net_status.h"

ipgeo_status_t ipgeo_parse(const char *text, size_t len, ipgeo_result_t *out)
{
    memset(out, 0, sizeof *out);
    json_t root = json_parse(text, len);
    if (root.p == nullptr || root.p[0] != '{') {
        return IPGEO_BAD_JSON;
    }
    json_t ok = json_get(root, "success");
    if (ok.p != nullptr && ok.n == 5 && strncmp(ok.p, "false", 5) == 0) {
        return IPGEO_LOOKUP_FAILED;
    }

    double lat, lon;
    if (!json_num(json_get(root, "latitude"), &lat) || !json_num(json_get(root, "longitude"), &lon) ||
        !(fabs(lat) <= 90.0) || !(fabs(lon) <= 180.0)) {
        return IPGEO_NO_PLACE;
    }
    /* A service with no idea where the address is may answer 0,0 (the ocean off Africa). */
    if (lat == 0.0 && lon == 0.0) {
        return IPGEO_NO_PLACE;
    }
    out->place.latitude = lat;
    out->place.longitude = lon;

    (void)json_str(json_get(root, "region"), out->region, sizeof out->region);
    (void)json_str(json_get(root, "country"), out->country, sizeof out->country);
    (void)json_str(json_get(root, "country_code"), out->country_code, sizeof out->country_code);
    (void)json_str(json_get(root, "city"), out->place.name, sizeof out->place.name);
    place_fold_ascii(out->place.name);
    place_fold_ascii(out->region);
    place_fold_ascii(out->country);
    if (out->place.name[0] == '\0') {
        const char *fallback = out->region[0] != '\0' ? out->region : out->country;
        snprintf(out->place.name, sizeof out->place.name, "%s", fallback);
    }
    if (out->place.name[0] == '\0') {
        memset(out, 0, sizeof *out);
        return IPGEO_NO_PLACE;
    }
    return IPGEO_OK;
}

void ipgeo_init(ipgeo_t *g, const hal_http_t *http, ipgeo_on_place_t on_place, void *user)
{
    memset(g, 0, sizeof *g);
    g->http = http;
    g->on_place = on_place;
    g->user = user;
}

static bool collect(void *user, const void *data, size_t len)
{
    ipgeo_t *g = user;
    if (len > sizeof g->reply - g->len) {
        g->overflow = true;
        return false;
    }
    memcpy(g->reply + g->len, data, len);
    g->len += len;
    return true;
}

static bool same_place(const ipgeo_result_t *a, const ipgeo_result_t *b)
{
    return strcmp(a->place.name, b->place.name) == 0 && fabs(a->place.latitude - b->place.latitude) < 0.01 &&
           fabs(a->place.longitude - b->place.longitude) < 0.01;
}

net_result_t ipgeo_run(void *user)
{
    ipgeo_t *g = user;
    g->len = 0;
    g->overflow = false;
    hal_http_req_t req = {.url = IPGEO_URL, .timeout_ms = IPGEO_HTTP_TIMEOUT_MS};
    hal_http_result_t res = g->http->get(g->http->ctx, &req, collect, g);
    if (res.err != HAL_HTTP_OK) {
        net_result_t r = net_from_http(res);
        LOG_W("lookup failed: %s (error %d, status %d)", net_status_name(r.status), (int)res.err, res.status);
        return r;
    }

    ipgeo_result_t found;
    ipgeo_status_t st = ipgeo_parse(g->reply, g->len, &found);
    if (st != IPGEO_OK) {
        LOG_W("reply not usable (parser status %d, %zu bytes)", (int)st, g->len);
        return (net_result_t){.status = NET_BAD_REPLY, .http_code = res.status};
    }
    bool changed = !g->have_last || !same_place(&g->last, &found);
    g->last = found;
    g->have_last = true;
    LOG_I("%s: %s, %s (%.4f, %.4f)", changed ? "found" : "unchanged", found.place.name, found.country,
          found.place.latitude, found.place.longitude);
    if (changed && g->on_place != nullptr) {
        g->on_place(g->user, &found);
    }
    return (net_result_t){.status = NET_OK, .http_code = res.status};
}
