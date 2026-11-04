/* Weather glyph widgets. The large one is built from layers that move (drops fall, rays turn, fog
 * lines drift; clouds stay still); the small ones are single static images. Only the "ui" task may call these. */
#ifndef GLYPH_H
#define GLYPH_H

#include "assets.h"
#include "lvgl.h"
#include "weather/weather.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A 112 px square that shows one glyph. `id` of WEATHER_GLYPH_NONE shows nothing. */
lv_obj_t *glyph_create(lv_obj_t *parent);

/* Shows `id`. With `animate` false the layers rest in their drawn pose (stale data). Calling it again
 * with the same arguments does nothing, so animations are not restarted on every refresh. */
void glyph_set(lv_obj_t *glyph, weather_glyph_t id, bool animate);

/* A static glyph of `px` (GLYPH_HOUR_PX or GLYPH_DAY_PX), tinted nothing, hidden for NONE. */
lv_obj_t *glyph_small_create(lv_obj_t *parent, int px);
void      glyph_small_set(lv_obj_t *image, int px, weather_glyph_t id);

#ifdef __cplusplus
}
#endif
#endif
