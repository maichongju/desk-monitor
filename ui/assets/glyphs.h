/* Types of the generated weather glyph tables (glyphs.c, written by tools/gen_assets.py). */
#ifndef GLYPHS_H
#define GLYPHS_H

#include <stdint.h>

#include "lvgl.h"
#include "weather/weather.h"

#ifdef __cplusplus
extern "C" {
#endif

/* How a layer moves; the motions are the ones of the mockup (docs/mockups/weather.html). */
typedef enum : uint8_t {
    GLYPH_ANIM_NONE,
    GLYPH_ANIM_DRIFT,     /* slides sideways by `amplitude` px and back */
    GLYPH_ANIM_SPIN,      /* one turn every 48 s around the pivot */
    GLYPH_ANIM_PULSE,     /* breathes by 6 percent around the pivot */
    GLYPH_ANIM_TWINKLE,   /* fades between a quarter and full */
    GLYPH_ANIM_FALL,      /* falls `amplitude` px and fades in and out */
    GLYPH_ANIM_SNOW,      /* falls and sways */
    GLYPH_ANIM_FLASH      /* lightning */
} glyph_anim_t;

typedef struct {
    const lv_image_dsc_t *img;
    int16_t               x, y;                /* top left inside the large glyph's box */
    glyph_anim_t          anim;
    uint16_t              delay_ms;
    int16_t               pivot_x, pivot_y;    /* inside the image, for spin and pulse */
    int16_t               amplitude;           /* px, for drift, fall and snow */
    uint32_t              tint;                /* 0xRRGGBB for an A8 mask, 0 for a coloured image */
} glyph_part_t;

typedef struct {
    const glyph_part_t *parts;
    uint8_t             count;
} glyph_art_t;

constexpr int GLYPH_LARGE_PX = 112;
constexpr int GLYPH_HOUR_PX = 48;
constexpr int GLYPH_DAY_PX = 36;
constexpr int GLYPH_MAX_PARTS = 6;

/* Indexed by weather_glyph_t; the NONE entry is empty. */
extern const glyph_art_t           glyph_large[WEATHER_GLYPH_COUNT];
extern const lv_image_dsc_t *const glyph_hour[WEATHER_GLYPH_COUNT];
extern const lv_image_dsc_t *const glyph_day[WEATHER_GLYPH_COUNT];

#ifdef __cplusplus
}
#endif
#endif
