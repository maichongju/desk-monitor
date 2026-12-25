/* The all-pages screen (docs/v2-guide.md, section 7): which tiles it has, where they lie, which of them carry an amber dot,
 * and how a picture of them is put together while it scrolls. Pure C, no LVGL, no platform headers. */
#ifndef ALL_PAGES_H
#define ALL_PAGES_H

#include <stdint.h>

#include "home_rows.h"
#include "printer/printer.h"
#include "settings.h"
#include "system/usage.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The screen it covers. */
constexpr int ALL_PAGES_WIDTH = 1280;
constexpr int ALL_PAGES_HEIGHT = 452;

constexpr int ALL_PAGES_COLUMNS = 4;
constexpr int ALL_PAGES_MARGIN = 16;
constexpr int ALL_PAGES_GAP = 14;           /* between rows */
constexpr int ALL_PAGES_TILE_W = 301;
constexpr int ALL_PAGES_TILE_TALL = 203;    /* up to eight tiles fill the screen */
constexpr int ALL_PAGES_TILE_SHORT = 170;   /* more: lower, so the next row peeks out */

/* The rows of tiles that scroll are drawn once, one picture a row (the gap above the tiles included), into pictures of the
 * whole screen that are free while this screen is open: the menu's and the two of the page slide. */
constexpr int ALL_PAGES_PICTURES = 3;
constexpr int ALL_PAGES_PITCH = ALL_PAGES_TILE_SHORT + ALL_PAGES_GAP;   /* the height of one row's picture */
constexpr int ALL_PAGES_PER_PICTURE = ALL_PAGES_HEIGHT / ALL_PAGES_PITCH;
constexpr int ALL_PAGES_ROWS_MAX = ALL_PAGES_PICTURES * ALL_PAGES_PER_PICTURE;
constexpr int ALL_PAGES_MAX = ALL_PAGES_ROWS_MAX * ALL_PAGES_COLUMNS;   /* tiles */

typedef enum : uint8_t {
    ALL_PAGES_HOME,
    ALL_PAGES_PAGE,       /* `index` is a settings_page_t */
    ALL_PAGES_SETTINGS,
    ALL_PAGES_EXAMPLE     /* a tile that leads nowhere, to try more than eight in the simulator and on a measuring build */
} all_pages_kind_t;

typedef struct {
    all_pages_kind_t kind;
    uint8_t          index;
} all_pages_tile_t;

/* Home, every page in the order of the settings (also one that is hidden: hiding only takes it out of the swipes), `examples`
 * example tiles, and Settings last. Returns how many, at most ALL_PAGES_MAX. */
[[nodiscard]] int all_pages_tiles(const settings_t *s, int examples, all_pages_tile_t out[ALL_PAGES_MAX]);

typedef struct {
    int count, rows;
    int tile_h;
    int height;       /* of all of it, the margins included; never less than the screen */
} all_pages_grid_t;

[[nodiscard]] all_pages_grid_t all_pages_grid(int count);

/* The top left corner of tile `i`, from the top of the content. */
void all_pages_place(const all_pages_grid_t *g, int i, int *x, int *y);

/* ---- the amber dot ---- */

/* The print failed or is paused, as far as the printer can be heard. A failure that was tapped away on Home has no dot.
 * `memory` may be nullptr. */
[[nodiscard]] bool all_pages_printer_dot(const printer_rec_t *p, rec_freshness_t age, const home_memory_t *memory);

/* A service with numbers has a problem or is down, or a limit of it is at USAGE_WARN_PCT or more. A limit that has reset does not count, nor does the estimate that
 * a week runs out. */
[[nodiscard]] bool all_pages_usage_dot(const usage_rec_t *u, uint32_t age_ms);

/* ---- scrolling ---- */

/* Where the picture of row `row` lies. */
typedef struct {
    uint8_t picture;   /* 0 to ALL_PAGES_PICTURES less 1 */
    int16_t y;
} all_pages_slot_t;

[[nodiscard]] all_pages_slot_t all_pages_slot(int row);

/* One strip across the whole screen: rows `from_y` to `from_y + h` of the picture of row `row`, at screen row `y`. */
typedef struct {
    uint8_t row;
    int16_t from_y, y, h;
} all_pages_strip_t;

/* The screen as strips of the row pictures, for tiles ALL_PAGES_TILE_SHORT high scrolled by `scroll` pixels (kept within the
 * content). The strips follow each other and fill the screen. Returns how many, at most ALL_PAGES_STRIPS. */
constexpr int ALL_PAGES_STRIPS = 8;
[[nodiscard]] int all_pages_strips(const all_pages_grid_t *g, int scroll, all_pages_strip_t out[ALL_PAGES_STRIPS]);

#ifdef __cplusplus
}
#endif
#endif
