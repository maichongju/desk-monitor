/* The controls: button, switch, choice bar, slider, bar, settings row and list row (docs/v2-guide.md, sections 2 and 3).
 * They are plain LVGL objects in one flat colour each, so LVGL draws them; place them with lv_obj_set_pos() or
 * lv_obj_align(). Only the "ui" task may call these. */
#ifndef CONTROLS_H
#define CONTROLS_H

#include "style.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum : uint8_t {
    CONTROLS_NORMAL,       /* 52 px high */
    CONTROLS_DANGER,       /* the same with red words: Forget, Remove */
    CONTROLS_DANGER_SURE,  /* red all over: the answer when it is asked again */
    CONTROLS_MAIN_ROW,     /* the main action, in a settings row */
    CONTROLS_MAIN,         /* the one main action, 72 px high */
    CONTROLS_MENU,         /* on a tile of the pull-down menu, 72 px high */
    CONTROLS_MENU_FOCUS,   /* the same on the blue tile of a running focus timer */
    CONTROLS_SQUARE,       /* 56 x 56 with an icon: the arrows of a row */
    CONTROLS_SQUARE_DANGER,   /* the same with a red icon: the cross that removes the row */
    CONTROLS_ROUND,        /* a 76 px circle with an icon: Settings in the menu */
} controls_look_t;

constexpr int CONTROLS_NO_ICON = -1;

/* As wide as its content, unless lv_obj_set_width() says otherwise. `icon` is an icon_t or CONTROLS_NO_ICON; `text` may be
 * nullptr. Listen for LV_EVENT_CLICKED. */
lv_obj_t *controls_button(lv_obj_t *parent, controls_look_t look, int icon, const char *text);

/* The word or the icon of a button changes, for example pause to resume. The button must have been made with one. */
void controls_button_set_text(lv_obj_t *button, const char *text);
void controls_button_set_icon(lv_obj_t *button, icon_t icon);

/* A normal or square button on a block that can do nothing now: it steps back and takes no touch. */
void controls_button_disable(lv_obj_t *button);

/* A switch or a choice bar that can do nothing now: dimmed, and it takes no touch. */
void controls_disable(lv_obj_t *control);

/* Listen for LV_EVENT_VALUE_CHANGED, which only a touch sends. The same holds for the choice bar and the slider. */
lv_obj_t *controls_switch(lv_obj_t *parent, bool on);
void controls_switch_set(lv_obj_t *sw, bool on);
bool controls_switch_on(const lv_obj_t *sw);

/* One of a few options, all visible. The texts are copied. */
lv_obj_t *controls_choice(lv_obj_t *parent, const char *const *options, int count, int chosen);
void controls_choice_set(lv_obj_t *choice, int chosen);
int  controls_choice_get(const lv_obj_t *choice);

/* A percentage, 44 px high in Settings and 56 in the menu. It cannot be dragged below `lowest`. */
lv_obj_t *controls_slider(lv_obj_t *parent, int w, int h, int lowest, int percent);
void controls_slider_set(lv_obj_t *slider, int percent);
int  controls_slider_get(const lv_obj_t *slider);

/* How full something is: 12 px high, not for touching. */
lv_obj_t *controls_bar(lv_obj_t *parent, int w, int percent, style_ramp_t color);
void controls_bar_set(lv_obj_t *bar, int percent, style_ramp_t color);
void controls_bar_set_height(lv_obj_t *bar, int h);   /* a bar that is not 12 px high */

/* A round dot of one colour, `size` wide, not for touching. It starts hidden. */
lv_obj_t *controls_dot(lv_obj_t *parent, int size);
void controls_dot_set(lv_obj_t *dot, bool shown, lv_color_t color);

/* A settings row: a name, a quiet line under it (or nullptr) and room for controls at the right, 66 px high. Put the
 * controls into controls_row_slot(). Tapping anywhere on a row with a switch turns the switch. */
lv_obj_t *controls_row(lv_obj_t *parent, int w, const char *name, const char *note);
lv_obj_t *controls_row_slot(lv_obj_t *row);
lv_obj_t *controls_row_note(lv_obj_t *row);   /* the label of the line under the name */

/* One name of a list, with an icon (or CONTROLS_NO_ICON); the chosen one has a lighter ground. Listen for
 * LV_EVENT_CLICKED. */
lv_obj_t *controls_list_row(lv_obj_t *parent, int w, int h, int icon, const char *name);
void controls_list_row_set_chosen(lv_obj_t *row, bool chosen);

#ifdef __cplusplus
}
#endif
#endif
