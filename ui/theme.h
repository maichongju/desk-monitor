/* Colours and fonts shared by the shell and the pages. Flat, calm, nothing under 20 px. */
#ifndef THEME_H
#define THEME_H

#include "lvgl.h"

#define COL_BG      lv_color_hex(0x0E1116)
#define COL_TRACK   lv_color_hex(0x2C3440)
#define COL_TEXT    lv_color_hex(0xE6EAF0)
#define COL_DIM     lv_color_hex(0x8A94A3)
#define COL_ACCENT  lv_color_hex(0x4FC3F7)
#define COL_PANEL   lv_color_hex(0x161B22)
#define COL_WARN    lv_color_hex(0xE0A458)

#define FONT_ICON   (&lv_font_montserrat_48)
#define FONT_TEXT   (&lv_font_montserrat_24)
#define FONT_LABEL  (&lv_font_montserrat_20)

#endif
