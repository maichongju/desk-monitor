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

/* The font budget of docs/design.md: 206 (clock), 112 and 30 light, 30, 24 and 20 regular. FONT_ICON is a stand-in for
 * the page stubs until the icon fonts exist. */
#define FONT_ICON   (&lv_font_montserrat_48)
#define FONT_CLOCK  (&font_light_206)   /* the Home clock: digits and the colon */
#define FONT_HERO   (&font_light_112)
#define FONT_DATE   (&font_regular_30)  /* the Home date line and AM or PM: letters and digits */
#define FONT_VALUE  (&font_light_30)
#define FONT_TEXT   (&font_regular_24)
#define FONT_LABEL  (&font_regular_20)
/* The on-screen keyboard and its field, as the mockups draw them: 26 for keys and typed text, 22 for "?123". */
#define FONT_KEY    (&font_regular_26)
#define FONT_KEY_SM (&font_regular_22)

#endif
