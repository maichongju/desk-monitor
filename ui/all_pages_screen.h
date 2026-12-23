/* The all-pages screen (docs/v2-guide.md, section 7): a tile for every page, opened by a swipe up from the bottom edge. What
 * it shows and where is in core/all_pages.h. It slides like the pull-down menu, as a finished picture where a hal_slide_t
 * moves it, and scrolls the same way when there are more than eight tiles. shell.c opens it and says when it may. Only the
 * "ui" task may call these. */
#ifndef ALL_PAGES_SCREEN_H
#define ALL_PAGES_SCREEN_H

#include "hal.h"
#include "lvgl.h"
#include "pages.h"
#include "settings.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool (*allowed)(void);                /* a swipe up may open it now */
    void (*open)(void);                  /* the swipe up: shell.c calls all_pages_screen_show() when it may */
    void (*page)(page_id_t id);          /* a tile: put the page on screen; the screen then slides away */
    void (*settings)(void);              /* the Settings tile; the screen has gone already */
    void (*covering)(bool on);           /* true while it hides everything: the pages may be hidden */
    void (*aim)(page_id_t id);           /* a finger on a tile: that page may be next (PAGE_COUNT: Settings) */
} all_pages_actions_t;

/* The tiles with an amber dot. */
typedef struct {
    bool printer, usage;
} all_pages_dots_t;

/* `settings` and `actions` must outlive the UI; `parent` is the screen. */
void all_pages_screen_create(lv_obj_t *parent, settings_t *settings, const all_pages_actions_t *actions);

/* Without one LVGL draws every step. `slide` must outlive the UI. */
void all_pages_screen_set_slide(const hal_slide_t *slide);

/* `here` is the page on screen, its tile is lighter (PAGE_COUNT: none). */
void all_pages_screen_show(bool on, page_id_t here, all_pages_dots_t dots);
void all_pages_screen_close_now(void);   /* without sliding: something else takes the screen */
bool all_pages_screen_shown(void);       /* also while it slides out */
bool all_pages_screen_moving(void);      /* it slides, or its tiles scroll as pictures */

/* The dots may change while it is open; cheap to call every tick. */
void all_pages_screen_set_dots(all_pages_dots_t dots);

/* The order or the hidden pages changed. */
void all_pages_screen_rebuild(void);

/* The pages under it are laid out anew: the picture of one kept for closing is not used. */
void all_pages_screen_forget(void);

/* Call after every lv_timer_handler(), also while pages move: it follows the finger that opens or closes the screen. */
void all_pages_screen_finger(void);

/* Call after every lv_timer_handler(), but not while pages move. */
void all_pages_screen_frame(void);

/* How far the tiles are scrolled, 0 while it is closed. */
int all_pages_screen_scrolled(void);

/* Example tiles that lead nowhere, to try more than eight (the simulator and the measuring build). */
void all_pages_screen_set_examples(int count);

#ifdef __cplusplus
}
#endif
#endif
