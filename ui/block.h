/* Blocks and tiles (docs/v2-guide.md, sections 2, 3 and 6). A page's blocks are drawn once into one solid picture as large
 * as the screen; the page's text, charts and controls are children of that picture. The hardware can copy a solid picture,
 * so a change of text never shades a block again. Only the "ui" task may call these. */
#ifndef BLOCK_H
#define BLOCK_H

#include "layout.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum : uint8_t {
    BLOCK_NORMAL,
    BLOCK_CHOSEN,         /* the tile whose chart is shown */
    BLOCK_FLAT,           /* steps back: a removed row, a stock that is on the list already */
    BLOCK_LIT,            /* good news */
    BLOCK_WARNING,
    BLOCK_FOCUS_UP,       /* focus time is up */
    BLOCK_SNOW,           /* the weather: snow, cloud, fog */
    BLOCK_RAIN,           /* rain, storm */
    BLOCK_SUN,
    BLOCK_NIGHT,
    BLOCK_UNKNOWN,        /* no weather yet */
    BLOCK_ADD,            /* an empty place with a dashed edge: "Add stock" */
    BLOCK_MENU,           /* the pull-down menu */
    BLOCK_MENU_TILE,
    BLOCK_MENU_FOCUS,     /* the menu tile of a running focus timer */
    BLOCK_SHAPE,          /* a grey shape while loading */
    BLOCK_SHAPE_WEATHER,  /* the same on a weather block */
    BLOCK_HERE,           /* on the all-pages screen: the page one came from */
    BLOCK_LOOK_COUNT
} block_look_t;

typedef struct {
    layout_rect_t at;
    block_look_t  look;
    uint8_t       radius;   /* GRID_BLOCK_RADIUS or GRID_TILE_RADIUS */
    bool          dim;      /* old data: half as strong */
} block_t;

constexpr int BLOCK_MAX = 52;   /* on one page, tiles and loading shapes included */

/* An empty page: the background, as large as the screen. Its picture is one of a few that all pages share: the page draws
 * it from its blocks when it is about to be drawn and has none. nullptr when memory ran out. */
lv_obj_t *block_page_create(lv_obj_t *parent);

/* Shows these blocks, drawn in order, so a tile that lies on a block comes after it. Compares with what is there and draws
 * only the blocks that changed; charts, rings and weather pictures on them follow by themselves. */
void block_page_set(lv_obj_t *page, const block_t *blocks, size_t count);

/* Draws the page's background now if it holds none, so that drawing the page need not wait for it, and says whether it
 * did. `obj` is a page or what a page stands on. For a page that is about to be drawn. */
bool block_page_ready(lv_obj_t *obj);

/* The look of a block for something that lies over a page and not on it: the pull-down menu. A plain LVGL object that LVGL
 * shades itself, so it costs no picture; only for what is drawn seldom. */
lv_obj_t *block_create(lv_obj_t *parent, layout_rect_t at, block_look_t look, int radius);
void block_set_look(lv_obj_t *block, block_look_t look);

/* Copies what the blocks look like under `obj` (`w` x `h` pixels, 3 bytes each, no gap between rows). `obj` lies on a block
 * page, at any depth. For the parts that compose their own picture. */
void block_copy_under(lv_obj_t *obj, int w, int h, uint8_t *out);

/* Draws one block of `look`, `w` x `h`, on the background into `pixels` (3 bytes each, no gap between rows): a ground that
 * many things may share as a picture. */
void block_picture(block_look_t look, int w, int h, int radius, uint8_t *pixels);

/* The event the page sends to everything on it that lies where blocks were drawn again. */
lv_event_code_t block_event_changed(void);

#ifdef __cplusplus
}
#endif
#endif
