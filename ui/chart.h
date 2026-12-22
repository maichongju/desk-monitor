/* Line charts (docs/v2-guide.md, section 5), composed over the blocks into one solid picture. Lies on a block page;
 * two such pictures must not overlap. Only the "ui" task may call these. */
#ifndef CHART_H
#define CHART_H

#include "style.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum : uint8_t {
    CHART_GLOW,    /* PC values: a smooth 4 px line with a wide faint line under it and a fill that fades out downwards */
    CHART_PRICE,   /* a large price chart: a 3 px line, a fill, a dashed base line and a dot at the last value */
    CHART_SPARK,   /* a small price chart: a 2 px line and a faint dashed base line */
} chart_look_t;

typedef struct {
    const float *values;      /* oldest first, evenly spaced; NAN is a gap */
    size_t       count;
    float        low, high;   /* the values at the bottom and the top. Both 0: fit them to the values and the base */
    float        base;        /* where the dashed line lies; NAN for none. CHART_GLOW has none */
    float        filled;      /* how much of the width the values take, 0 to 1, for a day that is not over; 0 means all of it */
    float        open, close; /* CHART_PRICE: darker before `open` and after `close`, shares of the width; 0 for none */
    style_ramp_t color;       /* left to right */
    bool         dim;         /* old data, on a block that is dimmed too */
} chart_data_t;

/* nullptr when memory ran out (it takes 3 bytes for a pixel and 8 for a column). */
lv_obj_t *chart_create(lv_obj_t *parent, int x, int y, int w, int h, chart_look_t look);

/* For a chart that fills a block down to its bottom: the inner radius of the block's corners there (its own radius less the
 * edge), 0 for a corner the chart does not reach. Call it before the first chart_set(). */
void chart_clip(lv_obj_t *chart, int left, int right);

/* Draws the chart again if it would look different. */
void chart_set(lv_obj_t *chart, const chart_data_t *data);

#ifdef __cplusplus
}
#endif
#endif
