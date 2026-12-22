/* Draws the weather pictures (sun, moon, clouds, rain, snow) from formulas straight into pixels, at any size and with
 * any part of a pixel as a position. No stored images: a cloud is three circles and a base, a ray is a rounded line.
 *
 * Why not LVGL objects: the board's graphics hardware (PPA) copies only solid pictures. See-through, turned or scaled
 * parts are drawn by the CPU through LVGL's general code, and LVGL places them on whole pixels, so slow movement steps.
 * Here every frame is composed into one solid picture, which the hardware can copy.
 *
 * ui/weather_picture.h is the LVGL object that shows it. */
#ifndef WEATHER_DRAW_H
#define WEATHER_DRAW_H

#include "weather/weather.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Pixels are 3 bytes, blue first, as LVGL's RGB888. x1 and y1 are the first column and row outside. */
typedef struct {
    int x0, y0, x1, y1;
} weather_box_t;

typedef struct {
    weather_glyph_t kind;
    int             px;        /* width and height */
    float           k, tx, ty; /* drawing units to pixels */
    bool            has_front;
    bool            started;
    weather_box_t   last;      /* what the moving parts covered in the frame before */
    uint8_t        *behind;    /* px * px * 3: the background and what never moves */
    uint8_t        *front;     /* px * px * 4: the cloud, drawn over what moves; premultiplied, alpha last */
    uint8_t        *out;       /* px * px * 3: the finished picture */
} weather_draw_t;

typedef enum { WEATHER_ALIGN_LEFT, WEATHER_ALIGN_CENTER, WEATHER_ALIGN_RIGHT } weather_align_t;

/* A moving picture of `px` holds a drawing of WEATHER_DRAW_CONTENT(px) at rest, this far from its top and its left (or right)
 * edge. The room around it is for what turns, sways and falls. For 128 px: a drawing of 112 px, 4 px from the edges. */
#define WEATHER_DRAW_MARGIN(px)  ((px) / 32)
#define WEATHER_DRAW_CONTENT(px) ((px) * 7 / 8)

/* Bytes `memory` must have for a picture of `px`. */
size_t weather_draw_memory(int px);

/* Prepares `kind`. `background` is what lies under the picture (px rows of px * 3 bytes, `stride` bytes apart); it is
 * copied. Call it again when the kind, the size or the background changes. */
void weather_draw_begin(weather_draw_t *w, void *memory, int px, weather_glyph_t kind, weather_align_t align,
                        const uint8_t *background, size_t stride);

/* Draws the picture as it is at `ms` into w->out and returns the part that changed (empty when nothing did). */
weather_box_t weather_draw_frame(weather_draw_t *w, uint32_t ms);

/* Milliseconds between frames for `kind`; 0 when it never moves. */
uint32_t weather_draw_interval(weather_glyph_t kind);

/* The still version for small sizes (hours and days): thicker parts, no movement. Draws onto `pixels`. `memory` as above,
 * free to reuse afterwards. */
void weather_draw_still(void *memory, int px, weather_glyph_t kind, uint8_t *pixels, size_t stride);

#ifdef __cplusplus
}
#endif
#endif
