#define LOG_TAG "flights-map"

#include "flights/flights_map.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "base/lockutil.h"
#include "base/logger.h"
#include "base/scheduler.h"

constexpr double PI = 3.14159265358979323846;
constexpr double EQUATOR_M_PER_PX = 156543.03392;   /* metres per pixel of a 256 px tile at zoom 0, at the equator */
constexpr int    ZOOM_MIN = 3;
constexpr int    ZOOM_MAX = 16;

/* ---- pure helpers ---- */

static double tile_m_per_px(double lat, int z)
{
    return EQUATOR_M_PER_PX * cos(lat * PI / 180.0) / (double)(1 << z);
}

static double wanted_m_per_px(int radius_nm)
{
    return radius_nm * 1852.0 / FMAP_RING_PX;
}

int fmap_zoom(double lat, int radius_nm)
{
    if (radius_nm < 1) {
        radius_nm = 1;
    }
    double c = cos(lat * PI / 180.0);
    if (c < 0.05) {
        c = 0.05;
    }
    int z = (int)lround(log2(EQUATOR_M_PER_PX * c / wanted_m_per_px(radius_nm)));
    return z < ZOOM_MIN ? ZOOM_MIN : z > ZOOM_MAX ? ZOOM_MAX : z;
}

size_t fmap_tile_url(char *buf, size_t cap, int z, int x, int y)
{
    int n = 1 << z;
    x = ((x % n) + n) % n;
    int len = snprintf(buf, cap, "https://tile.openstreetmap.org/%d/%d/%d.png", z, x, y);
    return len > 0 && (size_t)len < cap ? (size_t)len : 0;
}

const char *const *fmap_headers(void)
{
    static const char *const headers[] = {"User-Agent: SmartDashboard/0.1 (desk radar map)", "Accept: image/png", nullptr};
    return headers;
}

void fmap_locate(double lat, double lon, int z, int *tx, int *ty, double *px, double *py)
{
    double n = (double)(1 << z);
    double fx = (lon + 180.0) / 360.0 * n;
    double fy = (1.0 - asinh(tan(lat * PI / 180.0)) / PI) / 2.0 * n;
    *tx = (int)floor(fx);
    *ty = (int)floor(fy);
    *px = (1.0 + (fx - *tx)) * FMAP_TILE;
    *py = (1.0 + (fy - *ty)) * FMAP_TILE;
}

double fmap_src_per_px(double lat, int z, int radius_nm)
{
    return wanted_m_per_px(radius_nm) / tile_m_per_px(lat, z);
}

static inline int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

/* Bilinear sample of the block at the point (x, y), measured to pixel centres, with the edges repeated. Returns the
 * three channels as 0..255 scaled by 256 (so the weights stay in integers until the end). */
static void sample(const uint16_t *work, double x, double y, int *r, int *g, int *b)
{
    int x0 = (int)floor(x), y0 = (int)floor(y);
    int fx = (int)lround((x - x0) * 256.0), fy = (int)lround((y - y0) * 256.0);
    int xa = clampi(x0, 0, FMAP_WORK - 1), xb = clampi(x0 + 1, 0, FMAP_WORK - 1);
    int ya = clampi(y0, 0, FMAP_WORK - 1), yb = clampi(y0 + 1, 0, FMAP_WORK - 1);
    const uint16_t p[4] = {work[ya * FMAP_WORK + xa], work[ya * FMAP_WORK + xb], work[yb * FMAP_WORK + xa],
                           work[yb * FMAP_WORK + xb]};
    const int w[4] = {(256 - fx) * (256 - fy), fx * (256 - fy), (256 - fx) * fy, fx * fy};   /* sum to 65536 */
    long sr = 0, sg = 0, sb = 0;
    for (int i = 0; i < 4; i++) {
        sr += (long)w[i] * (((p[i] >> 11) & 31) * 255 / 31);
        sg += (long)w[i] * (((p[i] >> 5) & 63) * 255 / 63);
        sb += (long)w[i] * ((p[i] & 31) * 255 / 31);
    }
    *r = (int)(sr >> 16);
    *g = (int)(sg >> 16);
    *b = (int)(sb >> 16);
}

void fmap_compose(const uint16_t *work, double cx, double cy, double k, uint16_t *out)
{
    for (int oy = 0; oy < FMAP_SIZE; oy++) {
        double sy = cy + (oy + 0.5 - FMAP_SIZE / 2.0) * k - 0.5;
        for (int ox = 0; ox < FMAP_SIZE; ox++) {
            double sx = cx + (ox + 0.5 - FMAP_SIZE / 2.0) * k - 0.5;
            int r, g, b;
            sample(work, sx, sy, &r, &g, &b);
            r = r * FMAP_BRIGHTNESS / 100;
            g = g * FMAP_BRIGHTNESS / 100;
            b = b * FMAP_BRIGHTNESS / 100;
            out[oy * FMAP_SIZE + ox] = (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
        }
    }
}

/* ---- state ---- */

void flights_map_init(flights_map_t *m, const hal_http_t *http, const hal_clock_t *clock, png_inflate_t inflate,
                      void *inflate_user, fmap_buffers_t buf, fmap_storage_t storage)
{
    memset(m, 0, sizeof *m);
    m->http = http;
    m->clock = clock;
    m->inflate = inflate;
    m->inflate_user = inflate_user;
    m->buf = buf;
    m->storage = storage;
    m->radius_nm = 50;
    if (storage.load != nullptr && storage.load(storage.ctx, &m->meta, buf.image)) {
        m->have_image = true;
        m->version = 1;
    }
}

/* The picture is of this place: the same point to about 100 m, the same radius. */
static bool meta_matches(const fmap_meta_t *meta, double lat, double lon, int radius_nm)
{
    return fabs(meta->lat - lat) < 0.001 && fabs(meta->lon - lon) < 0.001 && meta->radius_nm == radius_nm;
}

bool flights_map_set_place(flights_map_t *m, double lat, double lon, int radius_nm)
{
    lock_take(m->lock);
    bool changed = !(m->have_place && m->lat == lat && m->lon == lon && m->radius_nm == radius_nm);
    if (changed) {
        m->lat = lat;
        m->lon = lon;
        m->radius_nm = radius_nm;
        m->have_place = true;
        m->gen++;
    }
    lock_give(m->lock);
    return changed;
}

bool flights_map_current(flights_map_t *m)
{
    lock_take(m->lock);
    bool ok = m->have_image && m->have_place && meta_matches(&m->meta, m->lat, m->lon, m->radius_nm);
    lock_give(m->lock);
    return ok;
}

uint32_t flights_map_version(flights_map_t *m)
{
    lock_take(m->lock);
    uint32_t v = m->version;
    lock_give(m->lock);
    return v;
}

/* ---- network ---- */

static bool collect(void *user, const void *data, size_t len)
{
    flights_map_t *m = user;
    if (len > sizeof m->reply - m->reply_len) {
        m->reply_over = true;
        return false;
    }
    memcpy(m->reply + m->reply_len, data, len);
    m->reply_len += len;
    return true;
}

static int64_t unix_now(const flights_map_t *m)
{
    return m->clock != nullptr && m->clock->unix_s != nullptr ? m->clock->unix_s(m->clock->ctx) : 0;
}

/* One tile into `m->tile`. No lock is held. */
static net_result_t fetch_tile(flights_map_t *m, int z, int x, int y)
{
    char url[FMAP_URL_MAX];
    if (fmap_tile_url(url, sizeof url, z, x, y) == 0) {
        return net_result(NET_ERROR_OTHER);
    }
    m->reply_len = 0;
    m->reply_over = false;
    hal_http_req_t req = {.url = url, .headers = fmap_headers(), .timeout_ms = FMAP_HTTP_TIMEOUT_MS,
                          .cancelled = sched_cancelled};
    net_result_t r = net_from_http(m->http->get(m->http->ctx, &req, collect, m));
    if (r.status != NET_OK) {
        if (r.status == NET_CANCELLED) {
            LOG_I("tile %d/%d/%d: dropped: not needed any more", z, x, y);
        } else {
            LOG_W("tile %d/%d/%d: fetch failed: %s", z, x, y, net_status_name(r.status));
        }
        return r;
    }
    if (!png_tile_decode(m->reply, m->reply_len, m->tile, (uint8_t *)m->buf.staging, FMAP_IMAGE_PX * sizeof m->buf.staging[0],
                         m->inflate, m->inflate_user)) {
        LOG_W("tile %d/%d/%d: cannot decode %zu bytes", z, x, y, m->reply_len);
        return (net_result_t){.status = NET_BAD_REPLY, .http_code = r.http_code};
    }
    return r;
}

net_result_t flights_map_run(void *user)
{
    flights_map_t *m = user;
    lock_take(m->lock);
    bool have_place = m->have_place;
    double lat = m->lat, lon = m->lon;
    int radius_nm = m->radius_nm;
    unsigned gen = m->gen;
    bool fresh = m->have_image && meta_matches(&m->meta, lat, lon, radius_nm);
    int64_t made_s = m->meta.unix_s;
    lock_give(m->lock);
    if (!have_place) {
        return net_result(NET_OK);
    }
    int64_t now_s = unix_now(m);
    if (fresh && (now_s == 0 || made_s == 0 || now_s - made_s < FMAP_MAX_AGE_S)) {
        return net_result(NET_OK);   /* the picture is good: nothing is asked */
    }

    int z = fmap_zoom(lat, radius_nm);
    int tx, ty;
    double px, py;
    fmap_locate(lat, lon, z, &tx, &ty, &px, &py);
    memset(m->buf.work, 0, FMAP_WORK_PX * sizeof m->buf.work[0]);
    net_result_t last = net_result(NET_OK);
    for (int dy = -1; dy <= 1; dy++) {
        for (int dx = -1; dx <= 1; dx++) {
            int y = ty + dy;
            if (y < 0 || y >= (1 << z)) {
                continue;   /* beyond the poles: left black */
            }
            if (m->clock != nullptr && m->clock->sleep_ms != nullptr && (dx != -1 || dy != -1)) {
                m->clock->sleep_ms(m->clock->ctx, FMAP_PACE_MS);
            }
            last = fetch_tile(m, z, tx + dx, y);
            if (last.status != NET_OK) {
                return last;   /* no half picture: all nine or none */
            }
            for (int row = 0; row < FMAP_TILE; row++) {
                memcpy(m->buf.work + ((dy + 1) * FMAP_TILE + row) * FMAP_WORK + (dx + 1) * FMAP_TILE, m->tile + row * FMAP_TILE,
                       FMAP_TILE * sizeof m->tile[0]);
            }
        }
    }
    fmap_compose(m->buf.work, px, py, fmap_src_per_px(lat, z, radius_nm), m->buf.staging);

    lock_take(m->lock);
    if (gen != m->gen) {   /* the place or the radius changed while we waited: this is the wrong map */
        lock_give(m->lock);
        LOG_I("settings changed during the fetch, dropped");
        return net_result(NET_CANCELLED);
    }
    memcpy(m->buf.image, m->buf.staging, FMAP_IMAGE_PX * sizeof m->buf.image[0]);
    m->meta = (fmap_meta_t){.lat = lat, .lon = lon, .radius_nm = radius_nm, .unix_s = now_s};
    m->have_image = true;
    m->version++;
    fmap_meta_t meta = m->meta;
    lock_give(m->lock);
    LOG_I("map made: zoom %d, %d nm", z, radius_nm);
    if (m->storage.save != nullptr) {
        (void)m->storage.save(m->storage.ctx, &meta, m->buf.image);
    }
    return last;
}
