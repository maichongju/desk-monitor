/* A ring that fills clockwise from the top (docs/v2-guide.md, section 5): 15 px wide with round ends, a faint glow, on a
 * faint full circle. Lies on a block page as one solid picture, so it must not overlap a chart or another ring. Only the
 * "ui" task may call these. */
#ifndef RING_H
#define RING_H

#include "style.h"

#ifdef __cplusplus
extern "C" {
#endif

/* `size` is the width and height of the whole picture: 120, 130 or 186. What stands in the middle is a child of the ring,
 * placed with lv_obj_center(). nullptr when memory ran out. */
lv_obj_t *ring_create(lv_obj_t *parent, int x, int y, int size);

/* `share` is 0 to 1; at 0 only the faint circle shows. The colours run from the bottom to the top. `dim` is for old data on
 * a block that is dimmed too. Draws again only what would look different. */
void ring_set(lv_obj_t *ring, float share, style_ramp_t color, bool dim);

#ifdef __cplusplus
}
#endif
#endif
