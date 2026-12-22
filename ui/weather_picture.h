/* The large weather picture as an LVGL object: weather_draw.h composes each frame, this shows it and keeps the time.
 * It stands still while its page is hidden. Only the "ui" task may call these. */
#ifndef WEATHER_PICTURE_H
#define WEATHER_PICTURE_H

#include "lvgl.h"
#include "weather/weather_draw.h"

#ifdef __cplusplus
extern "C" {
#endif

lv_obj_t *weather_picture_create(lv_obj_t *parent, int px, weather_align_t align);

/* Shows `kind` over `background`, the pixels under the picture (blue, green, red; `stride` bytes to a row), which are
 * copied. With `animate` false it shows one still moment (old data). */
void weather_picture_set(lv_obj_t *picture, weather_glyph_t kind, const uint8_t *background, size_t stride,
                         bool animate);

#ifdef __cplusplus
}
#endif
#endif
