#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "flights/flights_map.h"
#include "png_test_util.h"

/* ---- the pure helpers ---- */

static void helpers(void)
{
    /* Toronto: a 50 nm radar is nearest zoom 8; halving or doubling the radius moves one zoom level */
    assert(fmap_zoom(43.7001, 50) == 8);
    assert(fmap_zoom(43.7001, 25) == 9);
    assert(fmap_zoom(43.7001, 100) == 7);
    assert(fmap_zoom(43.7001, 27) == 9 && fmap_zoom(43.7001, 54) == 8 && fmap_zoom(43.7001, 108) == 7);   /* the metric radii */
    assert(fmap_zoom(89.0, 50) >= 3 && fmap_zoom(89.0, 1) <= 16);                                          /* clamped */

    double k = fmap_src_per_px(43.7001, 8, 50);
    assert(k > 1.13 && k < 1.15);   /* the 256 px tiles are shrunk a little */

    char url[FMAP_URL_MAX];
    assert(fmap_tile_url(url, sizeof url, 8, 71, 93) > 0);
    assert(strcmp(url, "https://tile.openstreetmap.org/8/71/93.png") == 0);
    assert(fmap_tile_url(url, sizeof url, 3, -1, 2) > 0 && strcmp(url, "https://tile.openstreetmap.org/3/7/2.png") == 0);   /* wraps */
    assert(fmap_tile_url(url, sizeof url, 3, 8, 2) > 0 && strcmp(url, "https://tile.openstreetmap.org/3/0/2.png") == 0);
    assert(fmap_tile_url(url, 10, 8, 71, 93) == 0);   /* does not fit */

    const char *const *h = fmap_headers();
    assert(strncmp(h[0], "User-Agent: SmartDashboard", 26) == 0 && strstr(h[0], "Mozilla") == nullptr);

    int tx, ty;
    double px, py;
    fmap_locate(0.0, 0.0, 1, &tx, &ty, &px, &py);   /* the corner where four tiles meet */
    assert(tx == 1 && ty == 1 && px == 256.0 && py == 256.0);
    fmap_locate(43.7001, -79.4163, 8, &tx, &ty, &px, &py);   /* the tiles fetched in the first test of the real service */
    assert(tx == 71 && ty == 93);
    assert(px > 256.0 && px < 512.0 && py > 256.0 && py < 512.0);   /* inside the middle tile of the block */
}

static uint16_t work[FMAP_WORK_PX], staging[FMAP_IMAGE_PX], image[FMAP_IMAGE_PX];

static void compose(void)
{
    /* white at 42 percent: 255 * 42 / 100 = 107 per channel */
    for (size_t i = 0; i < FMAP_WORK_PX; i++) {
        work[i] = 0xFFFF;
    }
    fmap_compose(work, 384.0, 384.0, 1.0, staging);
    const uint16_t want = (uint16_t)(((107 >> 3) << 11) | ((107 >> 2) << 5) | (107 >> 3));
    for (size_t i = 0; i < FMAP_IMAGE_PX; i++) {
        assert(staging[i] == want);
    }

    /* red on the left of x = 384, blue on the right: the picture splits at its middle column, and shrinking
     * (k = 2) keeps the split in the middle */
    for (int y = 0; y < FMAP_WORK; y++) {
        for (int x = 0; x < FMAP_WORK; x++) {
            work[y * FMAP_WORK + x] = x < 384 ? 0xF800 : 0x001F;
        }
    }
    for (double k = 1.0; k <= 2.0; k += 1.0) {
        fmap_compose(work, 384.0, 384.0, k, staging);
        uint16_t left = staging[190 * FMAP_SIZE + 10], right = staging[190 * FMAP_SIZE + 370];
        assert((left >> 11) > 8 && (left & 31) == 0);     /* red, dimmed */
        assert((right & 31) > 8 && (right >> 11) == 0);   /* blue, dimmed */
    }

    /* a point near the block's edge repeats the edge instead of reading outside it */
    fmap_compose(work, 5.0, 5.0, 1.0, staging);
    assert((staging[0] >> 11) > 8);
}

/* ---- the job, on a fake network ---- */

static struct {
    int            calls;
    char           urls[16][80];
    bool           agent_ok;
    int            fail_at;   /* the request (counting from 1) that fails with a network error; 0 = none */
    bool           garbage;   /* the tiles are not PNG files */
    const uint8_t *png;       /* what a tile request answers */
    size_t         png_len;
} net;

static uint8_t PLAIN[330 * 1024], CODED[330 * 1024];
static size_t  plain_len, coded_len;

/* Every pixel green (palette entry 0), and a picture whose pixel (x, y) is palette entry (x + 3 y) & 255, so a tile put
 * in the wrong place or turned shows up. */
static uint8_t TPAL[768];
static uint8_t timg[256 * 256];

static void make_tiles(void)
{
    for (int i = 0; i < 256; i++) {
        TPAL[3 * i] = (uint8_t)i;
        TPAL[3 * i + 1] = (uint8_t)(255 - i);
        TPAL[3 * i + 2] = (uint8_t)((i * 7) & 255);
    }
    uint8_t green[768] = {0, 255, 0};
    memset(timg, 0, sizeof timg);
    plain_len = make_png(PLAIN, 3, 8, green, timg, 256, 1, false, 1);
    for (int y = 0; y < 256; y++) {
        for (int x = 0; x < 256; x++) {
            timg[y * 256 + x] = (uint8_t)((x + 3 * y) & 255);
        }
    }
    coded_len = make_png(CODED, 3, 8, TPAL, timg, 256, 1, true, 1);
}

static hal_http_result_t fake_get(void *ctx, const hal_http_req_t *req, hal_http_sink_t sink, void *user)
{
    (void)ctx;
    if (net.calls < 16) {
        snprintf(net.urls[net.calls], sizeof net.urls[0], "%s", req->url);
    }
    net.calls++;
    net.agent_ok = req->headers != nullptr && strncmp(req->headers[0], "User-Agent: SmartDashboard", 26) == 0;
    if (net.fail_at == net.calls) {
        return (hal_http_result_t){.err = HAL_HTTP_ERR_NETWORK};
    }
    static const char JUNK[] = "this is not a picture";
    const void *body = net.garbage ? (const void *)JUNK : (const void *)net.png;
    size_t body_len = net.garbage ? sizeof JUNK - 1 : net.png_len;
    if (!sink(user, body, body_len)) {
        return (hal_http_result_t){.err = HAL_HTTP_ERR_ABORTED};
    }
    return (hal_http_result_t){.err = HAL_HTTP_OK, .status = 200};
}

static uint32_t fake_ms;
static int64_t  fake_unix = 1'800'000'000;
static int      sleeps;

static uint32_t clk_now(void *ctx)
{
    (void)ctx;
    return fake_ms;
}

static void clk_sleep(void *ctx, uint32_t ms)
{
    (void)ctx;
    sleeps++;
    fake_ms += ms;
}

static int64_t clk_unix(void *ctx)
{
    (void)ctx;
    return fake_unix;
}

static const hal_clock_t clock_ = {.now_ms = clk_now, .sleep_ms = clk_sleep, .unix_s = clk_unix};
static const hal_http_t  http_ = {.get = fake_get};

static struct {
    int         saves;
    fmap_meta_t meta;
    bool        has;
} disk;

static bool disk_load(void *ctx, fmap_meta_t *meta, uint16_t *img)
{
    (void)ctx;
    if (!disk.has) {
        return false;
    }
    *meta = disk.meta;
    for (size_t i = 0; i < FMAP_IMAGE_PX; i++) {
        img[i] = 0x1234;
    }
    return true;
}

static bool disk_save(void *ctx, const fmap_meta_t *meta, const uint16_t *img)
{
    (void)ctx;
    (void)img;
    disk.saves++;
    disk.meta = *meta;
    disk.has = true;
    return true;
}

static flights_map_t m;

static void job(void)
{
    net.png = PLAIN;
    net.png_len = plain_len;
    flights_map_init(&m, &http_, &clock_, stored_inflate, nullptr, (fmap_buffers_t){work, staging, image},
                     (fmap_storage_t){.load = disk_load, .save = disk_save});
    assert(!flights_map_current(&m) && flights_map_version(&m) == 0);

    /* no place yet: nothing is asked */
    assert(flights_map_run(&m).status == NET_OK && net.calls == 0);

    assert(flights_map_set_place(&m, 43.7001, -79.4163, 50));
    assert(!flights_map_set_place(&m, 43.7001, -79.4163, 50));   /* the same again changes nothing */
    net_result_t r = flights_map_run(&m);
    assert(r.status == NET_OK);
    assert(net.calls == 9);   /* the nine tiles around home at zoom 8, row by row */
    assert(strcmp(net.urls[0], "https://tile.openstreetmap.org/8/70/92.png") == 0);
    assert(strcmp(net.urls[4], "https://tile.openstreetmap.org/8/71/93.png") == 0);
    assert(strcmp(net.urls[8], "https://tile.openstreetmap.org/8/72/94.png") == 0);
    assert(net.agent_ok);
    assert(sleeps == 8);   /* a pause between requests, not before the first */
    assert(flights_map_current(&m) && flights_map_version(&m) == 1);
    assert(disk.saves == 1 && disk.meta.radius_nm == 50 && disk.meta.unix_s == fake_unix);
    /* green tiles, dimmed to 42 percent */
    assert(image[190 * FMAP_SIZE + 190] == (uint16_t)(((0 >> 3) << 11) | ((107 >> 2) << 5) | (0 >> 3)));

    /* a good picture is not made again, not even a week later but one day */
    net.calls = 0;
    fake_unix += FMAP_MAX_AGE_S - 86'400;
    assert(flights_map_run(&m).status == NET_OK && net.calls == 0);

    /* after a week it is made again */
    fake_unix += 2 * 86'400;
    assert(flights_map_run(&m).status == NET_OK && net.calls == 9);
    assert(flights_map_version(&m) == 2 && disk.saves == 2);

    /* another radius: the picture no longer matches, and is made for the new one (zoom 9, other tiles) */
    assert(flights_map_set_place(&m, 43.7001, -79.4163, 25));
    assert(!flights_map_current(&m));
    net.calls = 0;
    assert(flights_map_run(&m).status == NET_OK && net.calls == 9);
    assert(strstr(net.urls[0], "/9/") != nullptr);
    assert(flights_map_current(&m) && flights_map_version(&m) == 3);

    /* a failure part way leaves the old picture alone: all nine or none */
    assert(flights_map_set_place(&m, 51.5, -0.12, 25));
    net.calls = 0;
    net.fail_at = 5;
    uint16_t before = image[100];
    r = flights_map_run(&m);
    assert(r.status == NET_NO_CONNECTION && net.calls == 5);
    assert(flights_map_version(&m) == 3 && image[100] == before && !flights_map_current(&m));

    /* a tile that cannot be decoded is a bad reply */
    net.fail_at = 0;
    net.calls = 0;
    net.garbage = true;
    assert(flights_map_run(&m).status == NET_BAD_REPLY && net.calls == 1);
    net.garbage = false;

    /* the next run, with the network back, makes it */
    net.calls = 0;
    assert(flights_map_run(&m).status == NET_OK && flights_map_current(&m));
    assert(flights_map_version(&m) == 4);

    /* a picture loaded from storage counts as current for its place, and is kept until it is a week old */
    disk.meta = (fmap_meta_t){.lat = 43.7001, .lon = -79.4163, .radius_nm = 50, .unix_s = fake_unix - 86'400};
    disk.has = true;
    flights_map_init(&m, &http_, &clock_, stored_inflate, nullptr, (fmap_buffers_t){work, staging, image},
                     (fmap_storage_t){.load = disk_load, .save = disk_save});
    assert(flights_map_version(&m) == 1 && image[5] == 0x1234);
    assert(flights_map_set_place(&m, 43.7001, -79.4163, 50) && flights_map_current(&m));
    net.calls = 0;
    assert(flights_map_run(&m).status == NET_OK && net.calls == 0);

    /* a place far from the stored one is not shown */
    assert(flights_map_set_place(&m, 35.6, 139.7, 50) && !flights_map_current(&m));
}

/* The tiles land in the block at the right place: every pixel of a tile carries its own position. */
static void blit(void)
{
    flights_map_init(&m, &http_, &clock_, stored_inflate, nullptr, (fmap_buffers_t){work, staging, image}, (fmap_storage_t){});
    assert(flights_map_set_place(&m, 43.7001, -79.4163, 50));
    net.calls = 0;
    net.fail_at = 0;
    net.png = CODED;
    net.png_len = coded_len;
    assert(flights_map_run(&m).status == NET_OK && net.calls == 9);
    net.png = PLAIN;
    net.png_len = plain_len;
    for (int ty = 0; ty < 3; ty++) {
        for (int tx = 0; tx < 3; tx++) {
            for (int row = 0; row < FMAP_TILE; row += 17) {
                for (int col = 0; col < FMAP_TILE; col += 13) {
                    int i = (col + 3 * row) & 255;
                    assert(work[(ty * FMAP_TILE + row) * FMAP_WORK + tx * FMAP_TILE + col] ==
                           (uint16_t)(((TPAL[3 * i] >> 3) << 11) | ((TPAL[3 * i + 1] >> 2) << 5) | (TPAL[3 * i + 2] >> 3)));
                }
            }
        }
    }
}

static void edges(void)
{
    /* a tile row outside the world (north of the last row) is skipped, the rest still comes */
    flights_map_init(&m, &http_, &clock_, stored_inflate, nullptr, (fmap_buffers_t){work, staging, image}, (fmap_storage_t){});
    assert(flights_map_set_place(&m, 85.0, 10.0, 50));
    net.calls = 0;
    net.fail_at = 0;
    assert(flights_map_run(&m).status == NET_OK);
    assert(net.calls == 6 || net.calls == 9);   /* near the pole the row above may not exist */
}

int main(void)
{
    make_tiles();
    helpers();
    compose();
    job();
    blit();
    edges();
    printf("flights_map: ok\n");
    return 0;
}
