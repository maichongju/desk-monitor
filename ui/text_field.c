#include "text_field.h"

#include <stdio.h>
#include <string.h>

#include "text.h"

constexpr int EDGE = 2;
constexpr int ICON_X = 23;
constexpr int TEXT_X = 61;
constexpr int TEXT_Y = 45;       /* the baselines, from the top of the field */
constexpr int HINT_Y = 44;
constexpr int CARET_Y = 19;
constexpr int CARET_W = 3;
constexpr int CARET_H = 34;
constexpr int CARET_GAP = 6;
constexpr int END_PAD = 23;
constexpr int EYE_W = 70;        /* the touch, from the right end; the icon is in its middle */

static const char DOT[] = "\xE2\x80\xA2";
constexpr uint32_t DOT_CODE = 0x2022;

void text_field_create(text_field_t *f, lv_obj_t *parent, layout_rect_t at, icon_t icon, const char *hint, bool eye)
{
    *f = (text_field_t){.box = lv_obj_create(parent)};
    lv_obj_remove_style_all(f->box);
    lv_obj_set_scrollable(f->box, false);
    lv_obj_set_style_radius(f->box, GRID_BLOCK_RADIUS, 0);
    lv_obj_set_style_border_width(f->box, EDGE, 0);
    lv_obj_set_style_border_color(f->box, STYLE_MAIN, 0);
    lv_obj_set_style_pad_all(f->box, -EDGE, 0);   /* the places are from the outside */
    lv_obj_set_pos(icon_create(f->box, icon, STYLE_ICON_24, STYLE_QUIET), ICON_X, (TEXT_FIELD_H - STYLE_ICON_24) / 2);
    if (hint != nullptr) {
        f->hint = text_create(f->box, STYLE_BODY, STYLE_QUIET, hint);
        text_place(f->hint, TEXT_X, HINT_Y, LV_TEXT_ALIGN_LEFT);
    }
    f->words = text_at(f->box, TEXT_X, TEXT_Y, LV_TEXT_ALIGN_LEFT, STYLE_TITLE, STYLE_TEXT);
    lv_label_set_text_static(f->words, f->shown);
    f->caret = lv_obj_create(f->box);
    lv_obj_remove_style_all(f->caret);
    lv_obj_set_clickable(f->caret, false);
    lv_obj_set_size(f->caret, CARET_W, CARET_H);
    lv_obj_set_y(f->caret, CARET_Y);
    lv_obj_set_style_bg_color(f->caret, STYLE_MAIN, 0);
    lv_obj_set_style_bg_opa(f->caret, LV_OPA_COVER, 0);
    if (eye) {
        f->eye = lv_obj_create(f->box);
        lv_obj_remove_style_all(f->eye);
        lv_obj_set_scrollable(f->eye, false);
        lv_obj_set_size(f->eye, EYE_W, TEXT_FIELD_H);
        lv_obj_center(icon_create(f->eye, ICON_EYE, STYLE_ICON_24, STYLE_QUIET));
    }
    text_field_set_place(f, at);
}

void text_field_set_place(text_field_t *f, layout_rect_t at)
{
    lv_obj_set_pos(f->box, at.x, at.y);
    lv_obj_set_size(f->box, at.w, at.h);
    if (f->eye != nullptr) {
        lv_obj_set_pos(f->eye, at.w - EYE_W, 0);
    }
}

/* Writes what fits into `f->shown` and returns how wide it is. */
static int write_shown(text_field_t *f, const char *text, bool secret, int room)
{
    if (secret) {
        int dot = (int)lv_font_get_glyph_width(STYLE_TITLE.font, DOT_CODE, DOT_CODE) + STYLE_TITLE.spacing, n = (int)strlen(text);
        n = LV_MIN(n, room / dot);
        n = LV_MIN(n, (int)((sizeof f->shown - 1) / (sizeof DOT - 1)));
        for (int i = 0; i < n; i++) {
            memcpy(f->shown + (size_t)i * (sizeof DOT - 1), DOT, sizeof DOT - 1);
        }
        f->shown[(size_t)n * (sizeof DOT - 1)] = '\0';
        return n * dot;
    }
    while (text_width(STYLE_TITLE, text) > room) {
        text++;
    }
    snprintf(f->shown, sizeof f->shown, "%s", text);
    return text_width(STYLE_TITLE, text);
}

void text_field_show(text_field_t *f, const char *text, bool secret, bool active)
{
    bool empty = text[0] == '\0';
    int end = f->eye != nullptr ? EYE_W : END_PAD;
    int room = lv_obj_get_style_width(f->box, 0) - TEXT_X - end - CARET_GAP - CARET_W;
    int w = write_shown(f, text, secret, room);
    lv_label_set_text_static(f->words, f->shown);
    lv_obj_set_x(f->caret, TEXT_X + w + (empty ? 0 : CARET_GAP));
    lv_obj_set_hidden(f->caret, !active);
    lv_obj_set_style_border_opa(f->box, active ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    if (f->hint != nullptr) {
        lv_obj_set_hidden(f->hint, !empty || active);
    }
    if (f->eye != nullptr) {
        icon_set(lv_obj_get_child(f->eye, 0), secret ? ICON_EYE : ICON_EYEX, STYLE_ICON_24);
    }
}

void text_field_forget(text_field_t *f)
{
    memset(f->shown, 0, sizeof f->shown);
}
