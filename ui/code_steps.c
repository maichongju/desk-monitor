#include "code_steps.h"

#include <string.h>

#include "text.h"

constexpr int CIRCLE = 40;
constexpr int HALVES_GAP = 26;
constexpr size_t HALF = 3;

void code_steps_add(lv_obj_t *parent, int x, int y, const char *number, const char *words)
{
    lv_obj_t *circle = lv_obj_create(parent);
    lv_obj_remove_style_all(circle);
    lv_obj_set_clickable(circle, false);
    lv_obj_set_pos(circle, x, y);
    lv_obj_set_size(circle, CIRCLE, CIRCLE);
    lv_obj_set_style_radius(circle, CIRCLE / 2, 0);
    lv_obj_set_style_bg_color(circle, STYLE_BUTTON, 0);
    lv_obj_set_style_bg_opa(circle, LV_OPA_COVER, 0);
    text_place(text_create(parent, STYLE_BODY, STYLE_TEXT, number), x + CIRCLE / 2, y + CODE_STEPS_WORDS_Y, LV_TEXT_ALIGN_CENTER);
    text_place(text_create(parent, STYLE_BODY, STYLE_TEXT, words), x + CODE_STEPS_WORDS_X, y + CODE_STEPS_WORDS_Y,
               LV_TEXT_ALIGN_LEFT);
}

/* The large digits have no space among them, so the halves stand apart by themselves. */
void code_steps_code(lv_obj_t *parent, int x, int baseline, const char *code)
{
    for (size_t i = 0; i < 2; i++) {
        char half[HALF + 1] = {};
        memcpy(half, code + i * HALF, HALF);
        text_place(text_create(parent, STYLE_CODE, STYLE_TEXT, half), x, baseline, LV_TEXT_ALIGN_LEFT);
        x += text_width(STYLE_CODE, half) + HALVES_GAP;
    }
}
