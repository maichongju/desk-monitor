/* Changing page on a platform that cannot draw moving pages fast enough (hal_slide_t). The tile view still does the
 * scrolling, so the finger, the snap back and the page order are the same everywhere; only the drawing is replaced: LVGL
 * draws nothing while the pages move, and the platform slides finished pictures: the screen as it was, and pictures of
 * the pages around it. Those pictures are made ahead of time, while nobody touches the screen. Without a hal_slide_t none of this
 * runs. Only the "ui" task may call these. */
#ifndef SLIDE_H
#define SLIDE_H

#include "base/store.h"
#include "hal.h"
#include "lvgl.h"
#include "pages.h"

#ifdef __cplusplus
extern "C" {
#endif

/* `tv` is the tile view of the pages, `tiles` its PAGE_COUNT tiles; `slide` and `store` must outlive the UI. */
void slide_init(const hal_slide_t *slide, lv_obj_t *tv, lv_obj_t *const *tiles, const store_t *store);

/* Call after every lv_timer_handler(). `page` is the page on screen, `idle_ok` is false while something lies over it. */
void slide_frame(int page, bool idle_ok);

/* The pictures made ahead may show something old: make them again. */
void slide_forget(void);

/* They show a page as it was laid out before: none of them is used again. Not while pages move. */
void slide_drop(void);

/* Pages are moving. */
bool slide_active(void);

/* Lends the two page pictures to something that covers the pages (the all-pages screen): none are made until
 * slide_return(). False without pictures or while pages move. */
[[nodiscard]] bool slide_lend(lv_draw_buf_t **a, lv_draw_buf_t **b);
void slide_return(void);

/* Pages that are still moving go to the nearest one and the slide ends at once. Returns that page, or -1 when none moved:
 * the caller puts the tile view on it. */
[[nodiscard]] int slide_end_now(void);

/* For measuring: false lets LVGL draw the steps; true is the normal way. */
void slide_enable(bool on);

#ifdef __cplusplus
}
#endif
#endif
