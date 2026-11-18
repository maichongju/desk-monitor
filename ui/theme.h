/* Colours and fonts shared by the shell and the pages. Flat, calm, nothing under 20 px. */
#ifndef THEME_H
#define THEME_H

#include "assets.h"
#include "lvgl.h"

#define COL_BG      lv_color_hex(0x0E1116)
#define COL_TRACK   lv_color_hex(0x2C3440)
#define COL_TEXT    lv_color_hex(0xE6EAF0)
#define COL_DIM     lv_color_hex(0x8A94A3)
#define COL_ACCENT  lv_color_hex(0x4FC3F7)
#define COL_PANEL   lv_color_hex(0x161B22)
#define COL_WARN    lv_color_hex(0xE0A458)

/* Weather palette (docs/mockups/mockup.css). */
#define COL_COOL    lv_color_hex(0x5CD6D0)
#define COL_HOT     lv_color_hex(0xF0705A)
#define COL_OK      lv_color_hex(0x6FD79A)
#define COL_FAINT   lv_color_hex(0x4A526C)
#define COL_LINE    lv_color_hex(0x2A3040)   /* the mockup's 12 percent white line, on the dark background */

/* The font budget of docs/design.md, and the only sizes any page may use: 206 and 176 (clock), 112 and 56 light, 30, 24 and 20
 * regular. A new size is a decision for design.md first, not a line in a page. */
#define FONT_CLOCK  (&font_light_206)   /* the Home clock: digits and the colon */
#define FONT_CLOCK3 (&font_light_176)   /* the Home clock with Columns = 3: the same digits, narrower */
#define FONT_HERO   (&font_light_112)
#define FONT_DATE   (&font_regular_30)  /* the Home date line and AM or PM */
#define FONT_VALUE  (&font_regular_30)  /* the same 30 px font as FONT_DATE: one weight, so one file */
#define FONT_DRUM   (&font_light_56)    /* the selected row of a time picker drum: digits only */
#define FONT_TEXT   (&font_regular_24)
#define FONT_LABEL  (&font_regular_20)

#endif
