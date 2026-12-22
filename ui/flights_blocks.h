/* The pieces of the Flights page: the radar and the list. flights_page.c owns the page, its blocks and the choice; only these
 * files use this. Each `_build` adds its parts to the page once for a layout; each `_refresh` compares first. */
#ifndef FLIGHTS_BLOCKS_H
#define FLIGHTS_BLOCKS_H

#include "flights/flights.h"
#include "layout.h"
#include "style.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A colour as it is written: half as strong on old data. */
static inline lv_color_t flights_ink(lv_color_t color, bool old)
{
    return old ? style_dim(color, STYLE_BACKGROUND) : color;
}

/* ---- the radar, in flights_radar.c ---- */

constexpr int FLIGHTS_RING = 170;   /* the radius of the outer ring, in pixels; it stands for the radius of the record */

/* The radar's middle in its block. */
constexpr int FLIGHTS_MIDDLE_X = GRID_FLIGHTS_RADAR.w / 2;
constexpr int FLIGHTS_MIDDLE_Y = GRID_FLIGHTS_RADAR.h / 2;

void flights_radar_build(lv_obj_t *page, int radius_nm, int units, bool old);
void flights_radar_draw(void);   /* the dial, after the blocks of the page were drawn */
void flights_radar_refresh(const flights_rec_t *rec, int chosen);

/* ---- the list, in flights_list.c ---- */

void flights_list_build(lv_obj_t *page, bool old, void (*on_tap)(int index));
void flights_list_refresh(const flights_rec_t *rec, int chosen, int units);
void flights_list_show(int index);   /* scrolls as far as it takes to see that row */

#ifdef __cplusplus
}
#endif
#endif
