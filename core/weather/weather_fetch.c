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
    if (!store_publish(f->store, STORE_WEATHER, &rec, sizeof rec, SRC_LIVE, f->clock->now_ms(f->clock->ctx))) {
        LOG_E("cannot publish the record");
        return false;
    }
    LOG_I("updated for %s: %s", rec.city, weather_condition(rec.code, rec.is_day));
    return true;
}
