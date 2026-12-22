/* The weather pictures as LVGL objects: weather_draw.h composes them over the blocks (block.h), these show them and keep
 * the time. They lie on a block page. Only the "ui" task may call these. */
#ifndef WEATHER_PICTURE_H
#define WEATHER_PICTURE_H

#include "block.h"
#include "lvgl.h"
#include "weather/weather_draw.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The block a picture lies on. `dark`: the sun is down. What falls keeps its own colour at night. */
block_look_t weather_block_look(weather_glyph_t kind, bool dark);

/* ---- the large one (Home and Weather) ---- */

/* Its drawing is 112 px at rest and lies this far from the top and the left or right edge of the picture; the room is for
 * what turns and falls (WEATHER_DRAW_CONTENT and WEATHER_DRAW_MARGIN of weather_draw.h). */
constexpr int WEATHER_PICTURE = 128;
constexpr int WEATHER_PICTURE_MARGIN = WEATHER_DRAW_MARGIN(WEATHER_PICTURE);

/* It moves by itself, 20 or 30 times a second, and stands still while its page is hidden. */
lv_obj_t *weather_picture_create(lv_obj_t *parent, int x, int y, int px, weather_align_t align);

/* Shows `kind`. Old data (`old`) stands still and is half as strong. Does nothing when both are what is shown, and follows
 * by itself when the block under it changes. */
void weather_picture_set(lv_obj_t *picture, weather_glyph_t kind, bool old);

/* ---- the still ones: 80 and 48 px on Home, 32 px in the chart and the days of the Weather page ---- */

constexpr int WEATHER_STILL_SMALL = 32;

lv_obj_t *weather_still_create(lv_obj_t *parent, int x, int y, int px);
void weather_still_set(lv_obj_t *picture, weather_glyph_t kind, bool old);

#ifdef __cplusplus
}
#endif
#endif
