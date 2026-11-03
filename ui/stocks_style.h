/* The Stocks page's own colours, measured from docs/mockups/stocks.html. They differ a little from the shared
 * theme.h colours, so the page and its add screen use these. */
#ifndef STOCKS_STYLE_H
#define STOCKS_STYLE_H

#include "lvgl.h"

#define MIST   lv_color_hex(0xE9ECF5)
#define DIM    lv_color_hex(0x8E96B0)
#define UP     lv_color_hex(0x6FD79A)
#define DOWN   lv_color_hex(0xF0705A)
#define SELECT lv_color_hex(0x7CC4FF)   /* the selected row: this colour at 9 percent */

#endif
