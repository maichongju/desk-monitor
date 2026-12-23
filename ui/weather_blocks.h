/* The blocks of the Weather page. weather_page.c decides what is shown and calls `build` once for a layout (loading, new or
 * old data) and `refresh` when a value changed. Internal to the page. Only the "ui" task may call these. */
#ifndef WEATHER_BLOCKS_H
#define WEATHER_BLOCKS_H

#include "layout.h"
#include "style.h"
#include "weather/weather_view.h"

/* A colour as it looks with old data, on a block that is dimmed too. */
static inline lv_color_t weather_ink(lv_color_t color, bool old)
{
    return old ? style_dim(color, STYLE_BACKGROUND) : color;
}

/* weather_chart.c: the 24 hours, with their rain bars, small pictures and times. Not the two words above them. */
void weather_chart_build(lv_obj_t *page, bool old, bool bar);   /* `bar`: under the title bar (layout.h) */
void weather_chart_refresh(const weather_chart_t *chart, bool fahrenheit, bool use24);

/* weather_side.c: the wind, the sun and the air. */
layout_rect_t weather_side_place(int index, bool bar);
void weather_side_build(lv_obj_t *page, bool old, bool bar);
void weather_side_refresh(const weather_rec_t *w, const weather_sun_t *sun, bool mph, bool use24);

#endif
