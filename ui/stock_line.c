#include "stock_line.h"

#include "chart.h"
#include "stocks/stock_view.h"

lv_color_t stock_color(opt_i32_t change, bool old)
{
    lv_color_t color = !change.valid ? STYLE_QUIET : change.v < 0 ? STYLE_DOWN : STYLE_UP;
    return old ? style_dim(color, STYLE_BACKGROUND) : color;
}

void stock_line_set(lv_obj_t *chart, const stock_t *s, bool extended, bool old)
{
    static stock_chart_t day;   /* 1.3 KB: off the stack */
    stock_chart_day(s, extended, &day);
    lv_color_t color = stock_color(s->pct, false);   /* the chart dims it itself */
    chart_set(chart, &(chart_data_t){.values = day.values, .count = day.count, .base = day.base, .color = {color, color}, .dim = old});
}
