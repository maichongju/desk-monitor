/* The screen and the space the pages share. Every page takes its size from here, so a change is made in one place. */
#ifndef LAYOUT_H
#define LAYOUT_H

constexpr int LAYOUT_SCREEN_W = 1280;
constexpr int LAYOUT_SCREEN_H = 452;
constexpr int LAYOUT_BAR_H = 40;                                  /* the top bar, over the top of the screen */
constexpr int LAYOUT_AREA_H = LAYOUT_SCREEN_H - LAYOUT_BAR_H;     /* what is left under the bar */
constexpr int LAYOUT_MARGIN = 36;                                 /* left and right, and the bar's own padding */
constexpr int LAYOUT_EDGE = 10;                                   /* the gap above and below a page's content */
constexpr int LAYOUT_CONTENT_H = LAYOUT_AREA_H - 2 * LAYOUT_EDGE; /* the tallest a column or pane can be */

#endif
