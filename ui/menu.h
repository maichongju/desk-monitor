/* The pull-down menu (docs/v2-guide.md, section 7): brightness, Settings, the Focus timer, Screen off and Refresh. It lies
 * over whatever page is open. shell.c opens it and says what its words are made of. Only the "ui" task may call these. */
#ifndef MENU_H
#define MENU_H

#include "focus.h"
#include "hal.h"
#include "lvgl.h"
#include "settings.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    void (*settings)(void);     /* the gear */
    void (*wifi)(void);         /* the tile, while the Wi-Fi is lost */
    void (*screen_off)(void);
    void (*refresh)(void);
    void (*clock)(char *buf, size_t n);   /* the time now, for the top row */
} menu_actions_t;

/* What the shell knows at this moment. */
typedef struct {
    bool     wifi_lost;
    bool     attention;         /* something in Settings has an explanation: a dot on the gear */
    bool     updating;          /* a refresh was asked for and has not brought anything yet */
    bool     have_age;          /* the page that is open has data, this old */
    uint32_t age_ms;
} menu_info_t;

/* `settings`, `focus` and `actions` must outlive the UI. The menu starts, pauses and stops the timer; somebody else ticks it. */
void menu_create(lv_obj_t *parent, settings_t *settings, focus_t *focus, const menu_actions_t *actions);

/* The menu slides in from the top and out again. With a hal_slide_t finished pictures move, without one LVGL draws the
 * steps. `slide` must outlive the UI. */
void menu_set_slide(const hal_slide_t *slide);
void menu_show(bool on);
void menu_close_now(void);      /* without sliding: something else takes the screen */
/* The picture of the whole screen the menu slides with, nullptr without one. While the menu is closed the all-pages screen
 * borrows it; the two are never open together. */
lv_draw_buf_t *menu_picture(void);
bool menu_shown(void);          /* also while it slides out */
bool menu_moving(void);

/* Call after every lv_timer_handler(), but not while pages move. */
void menu_frame(void);

/* Call on every tick; it only draws while the menu is open. */
void menu_refresh(const menu_info_t *info);

/* A pull down on `obj` that starts no lower than `from_y` opens the menu. */
void menu_pull_from(lv_obj_t *obj, int from_y);

#ifdef __cplusplus
}
#endif
#endif
