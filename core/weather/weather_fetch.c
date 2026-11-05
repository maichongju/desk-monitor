#define LOG_TAG "weather"

#include "weather/weather_fetch.h"

#include <stdio.h>
#include <string.h>

#include "base/logger.h"

void weather_fetch_init(weather_fetch_t *f, const hal_http_t *http, const hal_clock_t *clock, store_t *store,
                        const place_t *place)
{
    memset(f, 0, sizeof *f);
    f->http = http;
    f->clock = clock;
    f->store = store;
    f->place = *place;
}

void weather_fetch_set_place(weather_fetch_t *f, const place_t *place)
{
    f->place = *place;
}

static bool collect(void *user, const void *data, size_t len)
{
    weather_fetch_t *f = user;
    if (len > sizeof f->reply - f->len) {
        f->overflow = true;
        return false;
    }
    memcpy(f->reply + f->len, data, len);
    f->len += len;
    return true;
}

static const char *describe(hal_http_err_t err)
{
    switch (err) {
    case HAL_HTTP_OK:          return "ok";
    case HAL_HTTP_ERR_NETWORK: return "no connection";
    case HAL_HTTP_ERR_TIMEOUT: return "timeout";
    case HAL_HTTP_ERR_STATUS:  return "server error";
    default:                   return "reply too big";
    }
}

/* The air quality for the place now, or the last reading when this request fails and the reading is
 * recent and from the same place. Missing otherwise: the block then shows a dash. */
static opt_i16_t fetch_aqi(weather_fetch_t *f, uint32_t now)
{
    char url[OPENMETEO_AIR_URL_MAX];
    if (openmeteo_air_url(url, sizeof url, &f->place) != 0) {
        f->len = 0;
        f->overflow = false;
        hal_http_req_t req = {.url = url, .timeout_ms = WEATHER_HTTP_TIMEOUT_MS};
        hal_http_result_t res = f->http->get(f->http->ctx, &req, collect, f);
        opt_i16_t aqi = {};
        if (res.err == HAL_HTTP_OK && openmeteo_parse_air(f->reply, f->len, &aqi) == OPENMETEO_OK && aqi.valid) {
            f->aqi = aqi;
            f->aqi_ms = now;
            f->aqi_place = f->place;
            return aqi;
        }
        LOG_W("air quality not updated: %s", res.err != HAL_HTTP_OK ? describe(res.err) : "reply not usable");
    }
    bool same = f->aqi_place.latitude == f->place.latitude && f->aqi_place.longitude == f->place.longitude;
    return f->aqi.valid && same && now - f->aqi_ms < WEATHER_AQI_KEEP_MS ? f->aqi : (opt_i16_t){};
}

bool weather_fetch_run(void *user)
{
    weather_fetch_t *f = user;
    char url[OPENMETEO_URL_MAX];
    if (openmeteo_url(url, sizeof url, &f->place) == 0) {
        LOG_E("url does not fit");
        return false;
    }
    f->len = 0;
    f->overflow = false;
    hal_http_req_t req = {.url = url, .timeout_ms = WEATHER_HTTP_TIMEOUT_MS};
    hal_http_result_t res = f->http->get(f->http->ctx, &req, collect, f);
    if (res.err != HAL_HTTP_OK) {
        LOG_W("fetch failed: %s (status %d)", describe(res.err), res.status);
        return false;
    }

    weather_rec_t rec;
    openmeteo_status_t st = openmeteo_parse(f->reply, f->len, &rec);
    if (st != OPENMETEO_OK) {
        LOG_W("reply not usable (parser status %d, %zu bytes)", (int)st, f->len);
        return false;
    }
    snprintf(rec.city, sizeof rec.city, "%s", f->place.name);
    uint32_t now = f->clock->now_ms(f->clock->ctx);
    rec.aqi = fetch_aqi(f, now);   /* a failure here never costs the forecast */
    if (!store_publish(f->store, STORE_WEATHER, &rec, sizeof rec, SRC_LIVE, now)) {
        LOG_E("cannot publish the record");
        return false;
    }
    LOG_I("updated for %s: %s", rec.city, weather_condition(rec.code, rec.is_day));
    return true;
}
