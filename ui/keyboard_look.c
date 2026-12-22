/* The keyboard of version 2. Apart from keyboard.c, which holds version 1's colours until its last screen is gone. */
#include "keyboard.h"

#include "layout.h"
#include "style.h"

static keyboard_fill_t flat(lv_color_t color)
{
    return (keyboard_fill_t){.color = color, .pressed = lv_color_mix(STYLE_TEXT, color, LV_OPA_20), .opa = LV_OPA_COVER,
                             .pressed_opa = LV_OPA_COVER};
}

const keyboard_look_t *keyboard_look_grid(void)
{
    static keyboard_look_t look;
    look = (keyboard_look_t){
        .w = GRID_W, .key_h = GRID_KEY_H, .row_gap = 9, .key_gap = 8, .inset = 62, .inset_capitals = 62, .radius = GRID_ROW_RADIUS,
        .key = flat(STYLE_KEY), .side = flat(STYLE_KEY_SIDE), .space = flat(STYLE_KEY), .go = flat(STYLE_MAIN),
        .go_icon = STYLE_TEXT, .symbols = "123",
    };
    return &look;
}
