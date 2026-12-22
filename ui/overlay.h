/* A small solid picture composed over the blocks, the shared base of chart.c and ring.c, and the few pixel helpers that
 * drawing needs. The board's hardware can copy only solid pictures, so what is see-through is mixed here, once per change,
 * instead of by LVGL on every redraw. Internal to ui/: pages use chart.h, ring.h and weather_picture.h. */
#ifndef OVERLAY_H
#define OVERLAY_H

#include "lvgl.h"

#include <math.h>
#include <stdint.h>

/* The first member of the part that owns it. */
typedef struct {
    lv_obj_t      *obj;
    int            w, h;
    uint8_t       *pixels;   /* w * h * 3: blue, green, red, as LVGL's RGB888 */
    lv_image_dsc_t image;
} overlay_t;

/* Makes the LVGL object and the pixels. `redraw` runs when the blocks under the picture were drawn again, with
 * `overlay` as the event's user data; it must compose the picture afresh. The object's user data is `overlay`, which is freed with
 * lv_free() when the object goes. Returns false when memory ran out (nothing is left behind but `overlay` itself). */
[[nodiscard]] bool overlay_init(overlay_t *overlay, lv_obj_t *parent, int x, int y, int w, int h, lv_event_cb_t redraw);

/* Start with the blocks under the picture; then draw on overlay->pixels; then show the result. */
void overlay_begin(overlay_t *overlay);
void overlay_end(overlay_t *overlay);

/* `alpha` is 0 to 1. */
static inline void overlay_mix(uint8_t *pixel, lv_color_t color, float alpha)
{
    int a = (int)(alpha * 256.0f + 0.5f);
    pixel[0] = (uint8_t)(pixel[0] + (((color.blue - pixel[0]) * a) >> 8));
    pixel[1] = (uint8_t)(pixel[1] + (((color.green - pixel[1]) * a) >> 8));
    pixel[2] = (uint8_t)(pixel[2] + (((color.red - pixel[2]) * a) >> 8));
}

static inline lv_color_t overlay_ramp(lv_color_t from, lv_color_t to, float t)
{
    return lv_color_mix(to, from, (uint8_t)(LV_CLAMP(0.0f, t, 1.0f) * 255.0f + 0.5f));
}

/* How much of a pixel is covered by a shape whose edge is `distance` away (negative inside). */
static inline float overlay_cover(float distance)
{
    return LV_CLAMP(0.0f, 0.5f - distance, 1.0f);
}

/* A line known by its height at the middle of every column (`w` of them, NAN where there is no line), for charts. The rows
 * that column `x` of a picture `h` high has to look at when the line reaches `reach` pixels to all sides; y0 > y1 for none. */
void overlay_line_rows(const float *line, int w, int h, int x, float reach, int *y0, int *y1);

/* How far the middle of a pixel is from that line; INFINITY when no part of it is within `reach` columns. */
float overlay_line_distance(const float *line, int w, int x, int y, float reach);

/* The distance from a point to a box of `w` x `h` at 0, 0 with round corners; negative inside. */
static inline float overlay_box_distance(float x, float y, float w, float h, float radius)
{
    float dx = fabsf(x - w / 2) - (w / 2 - radius);
    float dy = fabsf(y - h / 2) - (h / 2 - radius);
    float outside = hypotf(LV_MAX(dx, 0.0f), LV_MAX(dy, 0.0f));
    return outside + LV_MIN(LV_MAX(dx, dy), 0.0f) - radius;
}

#endif
