/* The blocks of Home's two rows (docs/v2-guide.md, section 7). home_page.c decides with core/home_rows.h which ones are
 * there, builds those once for a layout and then only refreshes them; a new layout is built afresh. Each `_build` adds its
 * block to the canvas and its parts to the page; each `_refresh` may be called on every tick, it compares first. Only
 * home_page.c uses this. */
#ifndef HOME_BLOCKS_H
#define HOME_BLOCKS_H

#include "block.h"
#include "home_rows.h"
#include "style.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A page while it is built. */
typedef struct {
    lv_obj_t *page;
    block_t   blocks[BLOCK_MAX];
    int       count;
} home_canvas_t;

/* What the words of a block are written in: half as strong on old data. */
typedef struct {
    lv_color_t text, quiet;
} home_ink_t;

/* ---- helpers, in home_page.c ---- */

void       home_block(home_canvas_t *c, layout_rect_t at, block_look_t look, int radius, bool dim);
void       home_shape(home_canvas_t *c, int x, int y, int w, int h, bool on_weather);   /* grey, while loading */
home_ink_t home_ink(home_data_t data, lv_color_t quiet);
lv_obj_t  *home_words(home_canvas_t *c, int x, int baseline, lv_text_align_t align, style_text_t style, lv_color_t color);

/* ---- the blocks ---- */

/* CPU and GPU side by side; without a graphics card, CPU and memory. */
void home_pc_build(home_canvas_t *c, layout_rect_t at, home_data_t data, bool has_gpu);
void home_pc_build_hot(home_canvas_t *c, layout_rect_t at, home_data_t data, const home_rows_t *rows, bool has_gpu);
void home_pc_refresh(const sys_rec_t *sys, const home_rows_t *rows, bool fahrenheit);

/* The next four days. */
void home_days_build(home_canvas_t *c, layout_rect_t at, home_data_t data);
void home_days_refresh(const weather_rec_t *weather, bool fahrenheit);

/* Rows in one block, or a tile for each. The names stand there before the first price does. */
void home_stocks_build(home_canvas_t *c, layout_rect_t at, home_data_t data, int count, bool tiles);
void home_stocks_refresh(const stocks_rec_t *stocks, const settings_t *settings);

/* `lit` is the reason the row is lit, or HOME_LIT_NONE. A block as wide as the row shows its main value larger. */
void home_print_build(home_canvas_t *c, layout_rect_t at, home_data_t data, home_lit_t lit);
void home_print_refresh(const printer_rec_t *printer, int now_minute, bool use24);

void home_plane_build(home_canvas_t *c, layout_rect_t at, home_data_t data);
void home_plane_refresh(const flights_rec_t *flights, int units);

/* A row for each service that has numbers. `age_ms` is how long ago the record came; `time` and `zone` give the local
 * time of a reset. */
void home_usage_build(home_canvas_t *c, layout_rect_t at, home_data_t data, const usage_rec_t *usage);
void home_usage_refresh(const usage_rec_t *usage, uint32_t age_ms, const time_rec_t *time, const char *zone, bool use24);

/* The Focus timer: running or paused, or (`up`) "Time is up". */
void home_focus_build(home_canvas_t *c, layout_rect_t at, bool up);
void home_focus_refresh(const focus_t *focus, bool use24);

#ifdef __cplusplus
}
#endif
#endif
