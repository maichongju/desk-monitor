/* The colour of a stock and the small line of its day, the same on Home and on the Stocks page. Only the "ui" task may call
 * these. */
#ifndef STOCK_LINE_H
#define STOCK_LINE_H

#include "stocks/stocks.h"
#include "style.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Up, down, or quiet while the change is unknown; half as strong on old data. */
lv_color_t stock_color(opt_i32_t change, bool old);

/* `chart` is a CHART_SPARK. */
void stock_line_set(lv_obj_t *chart, const stock_t *s, bool extended, bool old);

#ifdef __cplusplus
}
#endif
#endif
