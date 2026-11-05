/* The editable zone of the Weather page: a grid of 4 columns by 3 rows, filled with blocks of fixed
 * width (design.md "Weather page layout"). This module holds the grid rules: what each block is,
 * where a block fits, how a layout is stored in settings and what shows when data is missing.
 * Pure C, no LVGL, no platform headers. */
#ifndef WEATHER_LAYOUT_H
#define WEATHER_LAYOUT_H

#include <stdint.h>

#include "settings.h"
#include "weather/weather.h"

#ifdef __cplusplus
extern "C" {
#endif

constexpr int WL_COLS = 4;
constexpr int WL_ROWS = 3;

typedef enum : uint8_t {
    WL_NONE = 0,   /* empty cell */
    WL_HIGH_LOW,
    WL_SUN,
    WL_MOON,
    WL_RAIN,
    WL_UV,
    WL_WIND,
    WL_AIR,
    WL_BLOCK_COUNT
} wl_block_t;

/* Width in cells, 0 for WL_NONE and bad ids. */
int wl_width(wl_block_t b);

/* Name shown in the slot picker. */
const char *wl_name(wl_block_t b);

/* The block that starts in each cell; WL_NONE where nothing starts. A block of width 2 at column 1
 * leaves column 2 as WL_NONE and covered by it. */
typedef struct {
    wl_block_t start[WL_ROWS][WL_COLS];
} wl_layout_t;

/* Row 1 high and low then sun times; row 2 rain, UV, wind; row 3 air quality, rest free. */
wl_layout_t wl_default(void);

/* True when every block is inside the grid and none overlap. */
[[nodiscard]] bool wl_valid(const wl_layout_t *l);

/* The block covering a cell and the column it starts in, or WL_NONE (start_col is then -1). */
wl_block_t wl_at(const wl_layout_t *l, int row, int col, int *start_col);

/* Can `b` be put in the slot the user tapped? A tapped cell covered by a block means "replace that
 * block", an empty cell means "start here". The cells it needs must be inside the row and either
 * empty or covered by the block being replaced. WL_NONE (Empty) always fits. */
[[nodiscard]] bool wl_fits(const wl_layout_t *l, int row, int col, wl_block_t b);

/* Puts `b` in the slot as wl_fits() describes, clearing the replaced block. False (and no change)
 * when it does not fit. */
[[nodiscard]] bool wl_place(wl_layout_t *l, int row, int col, wl_block_t b);

/* Is the block drawn on the live page? Every placed block is, always (a missing value inside it
 * shows as a dash). */
[[nodiscard]] bool wl_visible(wl_block_t b, const weather_rec_t *w);

/* Storage: one settings word per row, 4 bits per cell. */
uint16_t wl_encode_row(const wl_layout_t *l, int row);

/* Rebuilds a layout from the three row words; falls back to the default when the result is not valid. */
wl_layout_t wl_decode(const uint16_t rows[WL_ROWS]);

/* Reads the layout from the settings, and writes it back (one settings_set per changed row). */
wl_layout_t wl_load(const settings_t *s);
void        wl_save(settings_t *s, const wl_layout_t *l, uint32_t now_ms);

#ifdef __cplusplus
}
#endif
#endif
