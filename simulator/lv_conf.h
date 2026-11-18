/* Minimal LVGL 9 configuration for the PC simulator.
 * Anything not set here takes LVGL's default (lv_conf_internal.h). */
#ifndef LV_CONF_H
#define LV_CONF_H

#define LV_COLOR_FORMAT_DEFAULT LV_COLOR_FORMAT_XRGB8888

/* The C library's malloc, not LVGL's own 8 MB pool, which ran out once the radar map (an image clipped to a circle, drawn
 * through a layer) was added. */
#define LV_USE_STDLIB_MALLOC  LV_STDLIB_CLIB
#define LV_USE_STDLIB_STRING  LV_STDLIB_BUILTIN
#define LV_USE_STDLIB_SPRINTF LV_STDLIB_BUILTIN
#define LV_MEM_SIZE (8 * 1024 * 1024)

#define LV_DEF_REFR_PERIOD 16

#define LV_USE_OS LV_OS_NONE

#define LV_USE_LOG 1
#define LV_LOG_LEVEL LV_LOG_LEVEL_WARN
#define LV_LOG_PRINTF 1

/* Fonts used by core/ */
#define LV_FONT_MONTSERRAT_14 1
#define LV_FONT_MONTSERRAT_20 1
#define LV_FONT_MONTSERRAT_24 1
#define LV_FONT_DEFAULT &lv_font_montserrat_20

/* SDL window + mouse (simulator only) */
#define LV_USE_SDL 1

/* The QR code on the printer setup screen */
#define LV_USE_QRCODE 1

/* Used for the --screenshot option */
#define LV_USE_SNAPSHOT 1

/* The picture of the plate on the Printer page is a PNG in memory; decoded pictures are kept so a redraw does not decode
 * it again. */
#define LV_USE_LODEPNG 1
#define LV_CACHE_DEF_SIZE (4 * 1024 * 1024)

#define LV_GRADIENT_MAX_STOPS 3   /* the Weather background has three stops */

#endif
