/* The refresh icon in the top right corner of a block (docs/v2-guide.md, section 7): the icon and its touch area, for
 * AI usage, Weather and Stocks; and for the last two what a tap fetches and how long the icon stays dim (core/reload.h).
 * Only the "ui" task may call these. */
#ifndef RELOAD_ICON_H
#define RELOAD_ICON_H

#include "layout.h"
#include "lvgl.h"
#include "pages.h"
#include "reload.h"

#ifdef __cplusplus
extern "C" {
#endif

constexpr int RELOAD_ICON_W = 24;
constexpr int RELOAD_ICON_TOUCH_W = 96;   /* in the block's corner */
constexpr int RELOAD_ICON_TOUCH_H = 72;

typedef struct {
    lv_obj_t *icon, *touch;
} reload_icon_t;

/* Puts them on `parent`: the icon `right` px from the block's right edge and `top` from its top. `cb` runs on a tap.
 * They start dim and take no touch. */
void reload_icon_create(reload_icon_t *r, lv_obj_t *parent, layout_rect_t block, int right, int top, lv_event_cb_t cb, void *user);

/* White and takes a touch, or `dim` and takes none. Compares first. */
void reload_icon_set(const reload_icon_t *r, bool ready, lv_color_t dim);

/* ---- a page's own data: Weather and Stocks ---- */

/* Who fetches. `ask` starts a fetch of the feed now and says whether it did; `busy` says whether its end is still to
 * come. Both must be given. The struct is copied; `user` must outlive the UI. */
typedef struct {
    bool (*ask)(pages_feed_t feed, void *user);
    bool (*busy)(pages_feed_t feed, void *user);
    void *user;
} reload_host_t;

void reload_icon_host(const reload_host_t *host);

typedef struct {
    reload_icon_t view;
    reload_t      state;   /* outlives a rebuild of the page */
    lv_color_t    dim;
    pages_feed_t  feed;
} page_reload_t;

/* As reload_icon_create(), with the tap and the look taken care of. Clear `view` before the page is cleaned. */
void page_reload_create(page_reload_t *p, pages_feed_t feed, lv_obj_t *parent, layout_rect_t block, int right, int top,
                        lv_color_t dim);

/* Call on every refresh of the page, also when nothing else changed. Does nothing without an icon on the page. */
void page_reload_step(page_reload_t *p);

#ifdef __cplusplus
}
#endif
#endif
