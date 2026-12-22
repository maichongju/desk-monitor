#include "drum.h"

#include <stdio.h>

#include "style.h"
#include "text.h"

/* All from the top of the block. */
constexpr int CAPTION_Y = 86;        /* the baseline */
constexpr int CELLS_Y = 101;
constexpr int CELL_H = 84;           /* three of them; the chosen value is in the middle one */
constexpr int CELL_RADIUS = 18;
constexpr int DOT = 8;
constexpr int DOT_GAP = 16;
constexpr int HALF_Y = 141;
constexpr int HALF_H = 80;
constexpr int HALF_GAP = 8;

static lv_obj_t *box(lv_obj_t *parent, int x, int y, int w, int h)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_set_scrollable(obj, false);
    lv_obj_set_clickable(obj, false);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, w, h);
    return obj;
}

static void fill(lv_obj_t *obj, lv_color_t color, int radius)
{
    lv_obj_set_style_bg_color(obj, color, 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(obj, radius, 0);
}

static void look(lv_obj_t *roller, style_text_t style, lv_color_t color, lv_part_t part)
{
    lv_obj_set_style_text_font(roller, style.font, part);
    lv_obj_set_style_text_letter_space(roller, style.spacing, part);
    lv_obj_set_style_text_color(roller, color, part);
    lv_obj_set_style_text_align(roller, LV_TEXT_ALIGN_CENTER, part);
    /* Both have a line for each cell, so that the chosen value moves with its neighbours. */
    lv_obj_set_style_text_line_space(roller, CELL_H - lv_font_get_line_height(style.font), part);
}

lv_obj_t *drum_create(lv_obj_t *parent, int x, int y, int w, const char *caption, const char *options, bool endless)
{
    text_place(text_create(parent, STYLE_LABEL, STYLE_QUIET, caption), x + w / 2, y + CAPTION_Y, LV_TEXT_ALIGN_CENTER);
    fill(box(parent, x, y + CELLS_Y + CELL_H, w, CELL_H), STYLE_BUTTON, CELL_RADIUS);
    lv_obj_t *roller = lv_roller_create(parent);
    lv_obj_remove_style_all(roller);
    look(roller, STYLE_LARGE, STYLE_DRUM_NEXT, LV_PART_MAIN);
    look(roller, STYLE_SHORT, STYLE_TEXT, LV_PART_SELECTED);
    lv_obj_set_style_anim_duration(roller, 200, 0);
    lv_roller_set_options(roller, options, endless ? LV_ROLLER_MODE_INFINITE : LV_ROLLER_MODE_NORMAL);
    lv_obj_set_pos(roller, x, y + CELLS_Y);
    lv_obj_set_width(roller, w);
    lv_roller_set_visible_row_count(roller, 3);
    return roller;
}

void drum_set_options(lv_obj_t *drum, const char *options)
{
    lv_roller_set_options(drum, options, LV_ROLLER_MODE_INFINITE);
}

void drum_set(lv_obj_t *drum, int row)
{
    if (drum_get(drum) != row) {
        lv_roller_set_selected(drum, (uint32_t)row, LV_ANIM_OFF);
    }
}

int drum_get(const lv_obj_t *drum)
{
    return (int)lv_roller_get_selected(drum);
}

void drum_numbers(char *buf, size_t cap, int first, int last, int step, bool two_digits)
{
    size_t at = 0;
    buf[0] = '\0';
    for (int i = first; i <= last && at < cap; i += step) {
        at += (size_t)snprintf(buf + at, cap - at, "%s%0*d", i > first ? "\n" : "", two_digits ? 2 : 1, i);
    }
}

void drum_dots(lv_obj_t *parent, int x, int y)
{
    int middle = y + CELLS_Y + 3 * CELL_H / 2;
    fill(box(parent, x - DOT / 2, middle - DOT_GAP / 2 - DOT, DOT, DOT), STYLE_QUIET, DOT / 2);
    fill(box(parent, x - DOT / 2, middle + DOT_GAP / 2, DOT, DOT), STYLE_QUIET, DOT / 2);
}

/* ---- AM and PM: the user data of the pair is which one is chosen ---- */

static void show_half(lv_obj_t *half, bool pm)
{
    lv_obj_set_user_data(half, (void *)(intptr_t)pm);
    for (int i = 0; i < 2; i++) {
        lv_obj_t *cell = lv_obj_get_child(half, i);
        bool on = pm == (i == 1);
        lv_obj_set_style_bg_opa(cell, on ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        text_set_color(lv_obj_get_child(cell, 0), on ? STYLE_TEXT : STYLE_QUIET);
    }
}

static void half_clicked(lv_event_t *e)
{
    lv_obj_t *cell = lv_event_get_current_target_obj(e), *half = lv_obj_get_parent(cell);
    bool pm = lv_obj_get_index(cell) == 1;
    if (pm != drum_half_pm(half)) {
        show_half(half, pm);
        lv_obj_send_event(half, LV_EVENT_VALUE_CHANGED, nullptr);
    }
}

lv_obj_t *drum_half_create(lv_obj_t *parent, int x, int y, bool pm)
{
    lv_obj_t *half = box(parent, x, y + HALF_Y, DRUM_HALF_W, 2 * HALF_H + HALF_GAP);
    for (int i = 0; i < 2; i++) {
        lv_obj_t *cell = box(half, 0, i * (HALF_H + HALF_GAP), DRUM_HALF_W, HALF_H);
        fill(cell, STYLE_BUTTON, CELL_RADIUS);
        lv_obj_set_clickable(cell, true);
        lv_obj_add_event_cb(cell, half_clicked, LV_EVENT_CLICKED, nullptr);
        lv_obj_center(text_create(cell, STYLE_BODY, STYLE_QUIET, i == 0 ? "AM" : "PM"));
    }
    show_half(half, pm);
    return half;
}

void drum_half_set(lv_obj_t *half, bool pm)
{
    if (drum_half_pm(half) != pm) {
        show_half(half, pm);
    }
}

bool drum_half_pm(const lv_obj_t *half)
{
    return lv_obj_get_user_data((lv_obj_t *)half) != nullptr;
}
