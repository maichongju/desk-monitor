#define LOG_TAG "weather"

#include "weather/weather_fetch.h"

#include <stdio.h>
#include <string.h>

#include "base/lockutil.h"
#include "base/logger.h"
#include "base/scheduler.h"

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
    lock_take(f->lock);
    f->place = *place;
    f->place_gen++;   /* a run in progress for the old place drops its answer */
    lock_give(f->lock);
}

void weather_fetch_get_place(weather_fetch_t *f, place_t *out)
{
    lock_take(f->lock);
    *out = f->place;
    lock_give(f->lock);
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

/* The air quality for the place now, or the last reading when this request fails and the reading is
 * recent and from the same place. Missing otherwise: the block then shows a dash. Only the worker touches the
 * air fields, so no lock is needed here. */
static opt_i16_t fetch_aqi(weather_fetch_t *f, const place_t *place, uint32_t now)
{
    char url[OPENMETEO_AIR_URL_MAX];
    if (openmeteo_air_url(url, sizeof url, place) != 0) {
        f->len = 0;
        f->overflow = false;
        hal_http_req_t req = {.url = url, .timeout_ms = WEATHER_HTTP_TIMEOUT_MS};
        hal_http_result_t res = f->http->get(f->http->ctx, &req, collect, f);
        opt_i16_t aqi = {};
        if (res.err == HAL_HTTP_OK && openmeteo_parse_air(f->reply, f->len, &aqi) == OPENMETEO_OK && aqi.valid) {
            f->aqi = aqi;
            f->aqi_ms = now;
            f->aqi_place = *place;
            return aqi;
        }
        LOG_W("air quality not updated: %s", res.err != HAL_HTTP_OK ? net_status_name(net_from_http(res).status)
                                                                       : "reply not usable");
    }
    bool same = f->aqi_place.latitude == place->latitude && f->aqi_place.longitude == place->longitude;
    return f->aqi.valid && same && now - f->aqi_ms < WEATHER_AQI_KEEP_MS ? f->aqi : (opt_i16_t){};
}

net_result_t weather_fetch_run(void *user)
{
    weather_fetch_t *f = user;
    lock_take(f->lock);
    place_t place = f->place;
    unsigned gen = f->place_gen;
    lock_give(f->lock);

    char url[OPENMETEO_URL_MAX];
    if (openmeteo_url(url, sizeof url, &place) == 0) {
        LOG_E("url does not fit");
        return net_result(NET_ERROR_OTHER);
    }
    f->len = 0;
    f->overflow = false;
    hal_http_req_t req = {.url = url, .timeout_ms = WEATHER_HTTP_TIMEOUT_MS, .cancelled = sched_cancelled};
    hal_http_result_t res = f->http->get(f->http->ctx, &req, collect, f);
    if (res.err != HAL_HTTP_OK) {
        net_result_t r = net_from_http(res);
        if (r.status == NET_CANCELLED) {
            LOG_I("fetch dropped: not needed any more");
        } else {
            LOG_W("fetch failed: %s (status %d)", net_status_name(r.status), res.status);
        }
        return r;
    }

    weather_rec_t *rec = &f->rec;
    openmeteo_status_t st = openmeteo_parse(f->reply, f->len, rec);
    if (st != OPENMETEO_OK) {
        LOG_W("reply not usable (parser status %d, %zu bytes)", (int)st, f->len);
        return (net_result_t){.status = NET_BAD_REPLY, .http_code = res.status};
    }
    snprintf(rec->city, sizeof rec->city, "%s", place.name);
    uint32_t now = f->clock->now_ms(f->clock->ctx);
    rec->aqi = fetch_aqi(f, &place, now);   /* a failure here never costs the forecast */

    lock_take(f->lock);
    bool moved = gen != f->place_gen;
    lock_give(f->lock);
    if (moved) {   /* the place changed while we waited: this forecast is for the wrong city */
        LOG_I("place changed during the fetch: dropped");
        return net_result(NET_CANCELLED);
    }
    if (!store_publish(f->store, STORE_WEATHER, rec, sizeof *rec, SRC_LIVE, now)) {
        LOG_E("cannot publish the record");
        return net_result(NET_ERROR_OTHER);
    }
    LOG_I("updated for %s: %s", rec->city, weather_condition(rec->code, rec->is_day));
    return (net_result_t){.status = NET_OK, .http_code = res.status};
}
