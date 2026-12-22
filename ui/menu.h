/* The pull-down menu (docs/v2-guide.md, section 7): brightness, Settings, the Focus timer, Screen off and Refresh. It lies
 * over whatever page is open. shell.c opens it and says what its words are made of. Only the "ui" task may call these. */
#ifndef MENU_H
#define MENU_H

#include "focus.h"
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

void menu_show(bool on);
bool menu_shown(void);

/* Call on every tick; it only draws while the menu is open. */
void menu_refresh(const menu_info_t *info);

/* A pull down on `obj` that starts no lower than `from_y` opens the menu. */
void menu_pull_from(lv_obj_t *obj, int from_y);

#ifdef __cplusplus
}
#endif
#endif
