/* The map behind the Flights radar (docs/mockups/flights.html): one picture of the land around the home point, made
 * on the device from OpenStreetMap tiles. The nine tiles around home at one zoom level are fetched, stitched,
 * cut to the radar's scale and darkened, and the result is a 380 x 380 RGB565 image the page shows under the rings.
 *
 * OSM's tile usage policy (operations.osmfoundation.org/policies/tiles) is followed like this: tiles are fetched only
 * for a map that is on screen (the job is paused while another page shows), one request at a time with a short pause,
 * with a plain User-Agent that names the app and no Referer, over https, and the picture is made again no sooner than
 * FMAP_MAX_AGE_S (the policy's floor for a cache that cannot read the cache headers). The "(c) OpenStreetMap" credit is
 * drawn by the page. The tile address is built in one place (fmap_tile_url) so it can move to another provider.
 *
 * Pure C: the network comes in through hal_http_t, and the zlib inflate that PNG needs (png_tile.h) through a callback, so
 * the tests use fakes and each platform supplies its own (zlib in the simulator, the ESP32-P4 ROM's tinfl on the board).
 * The three buffers are the caller's: `work` (FMAP_WORK_PX), `staging` and `image` (FMAP_IMAGE_PX each), so the board can
 * put them in PSRAM. `staging` also holds a tile's inflated data while the tiles come in. */
#ifndef FLIGHTS_MAP_H
#define FLIGHTS_MAP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "hal.h"
#include "base/net_status.h"
#include "flights/png_tile.h"

#ifdef __cplusplus
extern "C" {
#endif

constexpr int      FMAP_SIZE = 380;                      /* the picture is the radar's 380 px box */
constexpr int      FMAP_RING_PX = 184;                   /* the outer ring's radius in it: the home point is at its centre */
constexpr int      FMAP_TILE = 256;
constexpr int      FMAP_WORK = 3 * FMAP_TILE;            /* the nine tiles side by side */
constexpr size_t   FMAP_IMAGE_PX = (size_t)FMAP_SIZE * FMAP_SIZE;
constexpr size_t   FMAP_WORK_PX = (size_t)FMAP_WORK * FMAP_WORK;
constexpr size_t   FMAP_TILE_PX = (size_t)FMAP_TILE * FMAP_TILE;
constexpr size_t   FMAP_TILE_REPLY_MAX = 128 * 1024;     /* an OSM PNG tile is 20 to 45 KB */
constexpr uint32_t FMAP_HTTP_TIMEOUT_MS = 15'000;
constexpr uint32_t FMAP_PACE_MS = 250;                   /* pause between two tile requests */
constexpr int      FMAP_BRIGHTNESS = 42;                 /* percent: the colours stay, the planes stand out */
constexpr int64_t  FMAP_MAX_AGE_S = 7 * 24 * 3600;       /* the picture is not made again before this */
constexpr int      FMAP_URL_MAX = 80;
static_assert(FMAP_IMAGE_PX * sizeof(uint16_t) >= PNG_TILE_SCRATCH, "the staging buffer must hold a tile's inflated data");

/* What the picture shows and when it was made. `unix_s` is 0 when the time was not known. */
typedef struct {
    double  lat, lon;
    int     radius_nm;
    int64_t unix_s;
} fmap_meta_t;

/* Where the finished picture is kept between runs (a file in the simulator, flash on the board). Both optional.
 * `load` fills `image` (FMAP_IMAGE_PX pixels) and `meta` and returns true when it had one. */
typedef struct {
    void *ctx;
    bool (*load)(void *ctx, fmap_meta_t *meta, uint16_t *image);
    bool (*save)(void *ctx, const fmap_meta_t *meta, const uint16_t *image);
} fmap_storage_t;

/* ---- pure helpers ---- */

/* The tile zoom whose pixels are nearest the radar's: FMAP_RING_PX pixels stand for `radius_nm`. */
[[nodiscard]] int fmap_zoom(double lat, int radius_nm);

/* "https://tile.openstreetmap.org/{z}/{x}/{y}.png". x wraps round the world. Returns the length, 0 when it does not fit. */
size_t fmap_tile_url(char *buf, size_t cap, int z, int x, int y);

/* Header lines for every tile request: a plain, honest client name. */
const char *const *fmap_headers(void);

/* The tile that holds the home point (`*tx`, `*ty`) and the point's position in the 3 x 3 block of tiles around it,
 * in pixels from the block's corner. */
void fmap_locate(double lat, double lon, int z, int *tx, int *ty, double *px, double *py);

/* How many source pixels one picture pixel covers at this zoom (1 = as is, above 1 = shrunk). */
[[nodiscard]] double fmap_src_per_px(double lat, int z, int radius_nm);

/* Cuts the picture out of the 3 x 3 block `work` (FMAP_WORK_PX pixels) around its point (cx, cy), `k` source pixels
 * per picture pixel, smoothing as it shrinks, and darkens it to FMAP_BRIGHTNESS percent. `out` is FMAP_IMAGE_PX pixels. */
void fmap_compose(const uint16_t *work, double cx, double cy, double k, uint16_t *out);

/* ---- the job ---- */

typedef struct {
    uint16_t *work, *staging, *image;
} fmap_buffers_t;

typedef struct {
    const hal_http_t  *http;
    const hal_clock_t *clock;
    const hal_lock_t  *lock;       /* set after init when the UI and a worker share this; nullptr = one task */
    png_inflate_t      inflate;
    void              *inflate_user;
    fmap_buffers_t     buf;
    fmap_storage_t     storage;
    /* guarded by `lock` */
    double             lat, lon;
    int                radius_nm;
    bool               have_place;
    unsigned           gen;        /* counts changes of place and radius, so a run can tell it was overtaken */
    bool               have_image;
    fmap_meta_t        meta;       /* what `image` shows */
    uint32_t           version;    /* grows by one whenever `image` is replaced; 0 = none yet */
    /* the worker's own */
    uint8_t            reply[FMAP_TILE_REPLY_MAX];
    size_t             reply_len;
    bool               reply_over;
    uint16_t           tile[FMAP_TILE_PX];
} flights_map_t;

/* Everything passed in must outlive `m`. Loads the stored picture when `storage.load` has one. */
void flights_map_init(flights_map_t *m, const hal_http_t *http, const hal_clock_t *clock, png_inflate_t inflate,
                      void *inflate_user, fmap_buffers_t buf, fmap_storage_t storage);

/* The home point and the radius the radar draws (flights_radius_nm()). True when it changed, so the caller can trigger
 * the job. A picture of another place or radius is no longer shown (flights_map_current). */
bool flights_map_set_place(flights_map_t *m, double lat, double lon, int radius_nm);

/* True while the picture shows the current place and radius. Cheap; the UI task calls it. */
[[nodiscard]] bool flights_map_current(flights_map_t *m);

/* How many times the picture was replaced, so a page can tell it needs to redraw. */
[[nodiscard]] uint32_t flights_map_version(flights_map_t *m);

/* The scheduler job (sched_spec_t.run_net with `user` = the flights_map_t): makes the picture when there is none for
 * the current place and radius or it is older than FMAP_MAX_AGE_S, else returns NET_OK at once. */
net_result_t flights_map_run(void *user);

#ifdef __cplusplus
}
#endif
#endif
