#include "controls.h"

#include "layout.h"
#include "text.h"

constexpr int BIG_H = 72;
constexpr int ROUND = 76;
constexpr int SQUARE = 56;
constexpr int SWITCH_W = 76;
constexpr int SWITCH_H = 44;
constexpr int BAR_H = 12;
constexpr int ROW_H = 66;
constexpr int NOTE_STEP = 32;   /* from a row's name to the line under it */
constexpr int INSET = 4;   /* between a track and what moves in it */

/* An object without LVGL's own look, that does not scroll. */
static lv_obj_t *box(lv_obj_t *parent, int w, int h)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_set_scrollable(obj, false);
    lv_obj_set_size(obj, w, h);
    return obj;
}

static void fill(lv_obj_t *obj, lv_color_t color, int radius, lv_style_selector_t part)
{
    lv_obj_set_style_bg_color(obj, color, part);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, part);
    lv_obj_set_style_radius(obj, radius, part);
}

static void in_a_row(lv_obj_t *obj, int gap, lv_flex_align_t main)
{
    lv_obj_set_flex_flow(obj, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(obj, main, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(obj, gap, 0);
}

static lv_obj_t *child_of(const lv_obj_t *obj, const lv_obj_class_t *kind)
{
    for (uint32_t i = 0; i < lv_obj_get_child_count(obj); i++) {
        lv_obj_t *child = lv_obj_get_child(obj, (int32_t)i);
        if (lv_obj_check_type(child, kind)) {
            return child;
        }
    }
    return nullptr;
}

/* ---- button ---- */

lv_obj_t *controls_button(lv_obj_t *parent, controls_look_t look, int icon, const char *text)
{
    bool menu = look == CONTROLS_MENU || look == CONTROLS_MENU_FOCUS;
    bool square = look == CONTROLS_SQUARE || look == CONTROLS_SQUARE_DANGER;
    bool round = look == CONTROLS_ROUND, big = menu || look == CONTROLS_MAIN;
    lv_color_t back = look == CONTROLS_MAIN || look == CONTROLS_MAIN_ROW ? STYLE_MAIN
                      : look == CONTROLS_DANGER_SURE ? STYLE_FAILED
                      : look == CONTROLS_MENU_FOCUS ? STYLE_MENU_BUTTON_FOCUS
                      : menu || round               ? STYLE_MENU_BUTTON
                                                    : STYLE_BUTTON;
    lv_color_t front = look == CONTROLS_DANGER || look == CONTROLS_SQUARE_DANGER ? STYLE_FAILED
                       : look == CONTROLS_DANGER_SURE                            ? STYLE_ON_FAILED
                                                                                 : STYLE_TEXT;
    lv_obj_t *button = box(parent, round ? ROUND : square ? SQUARE : LV_SIZE_CONTENT,
                           round ? ROUND : square ? SQUARE : big ? BIG_H : GRID_BUTTON_H);
    fill(button, back, round ? ROUND / 2 : menu ? 20 : GRID_CONTROL_RADIUS, 0);
    lv_obj_set_style_bg_color(button, lv_color_mix(STYLE_TEXT, back, LV_OPA_10), LV_STATE_PRESSED);
    lv_obj_set_style_pad_hor(button, round || square ? 0 : look == CONTROLS_MAIN ? 32 : 20, 0);
    in_a_row(button, 10, LV_FLEX_ALIGN_CENTER);
    if (icon != CONTROLS_NO_ICON) {
        icon_create(button, (icon_t)icon, menu || round ? STYLE_ICON_36 : STYLE_ICON_24, front);
    }
    if (text != nullptr) {
        text_create(button, menu ? STYLE_TITLE : STYLE_BODY, front, text);
    }
    return button;
}

void controls_button_set_text(lv_obj_t *button, const char *text)
{
    text_set(child_of(button, &lv_label_class), text);
}

void controls_button_set_icon(lv_obj_t *button, icon_t icon)
{
    lv_obj_t *image = child_of(button, &lv_image_class);
    icon_set(image, icon, (style_icon_t)lv_image_get_src_width(image));
}

void controls_button_disable(lv_obj_t *button)
{
    lv_obj_set_clickable(button, false);
    lv_obj_set_style_bg_color(button, STYLE_BUTTON_OFF, 0);
    lv_obj_t *image = child_of(button, &lv_image_class), *label = child_of(button, &lv_label_class);
    if (image != nullptr) {
        icon_set_color(image, STYLE_BUTTON_OFF_TEXT);
    }
    if (label != nullptr) {
        text_set_color(label, STYLE_BUTTON_OFF_TEXT);
    }
}

void controls_disable(lv_obj_t *control)
{
    lv_obj_set_style_opa(control, (LV_OPA_COVER * 35) / 100, 0);
    lv_obj_add_state(control, LV_STATE_DISABLED);
    lv_obj_set_clickable(control, false);
    for (uint32_t i = 0; i < lv_obj_get_child_count(control); i++) {
        lv_obj_set_clickable(lv_obj_get_child(control, (int32_t)i), false);
    }
}

/* ---- switch ---- */

lv_obj_t *controls_switch(lv_obj_t *parent, bool on)
{
    lv_obj_t *sw = lv_switch_create(parent);
    lv_obj_remove_style_all(sw);
    lv_obj_set_size(sw, SWITCH_W, SWITCH_H);
    lv_obj_set_ext_click_area(sw, INSET);
    fill(sw, STYLE_SWITCH_OFF, SWITCH_H / 2, 0);
    fill(sw, STYLE_MAIN, SWITCH_H / 2, LV_PART_INDICATOR | LV_STATE_CHECKED);
    fill(sw, STYLE_TEXT, SWITCH_H / 2, LV_PART_KNOB);
    lv_obj_set_style_pad_all(sw, -INSET, LV_PART_KNOB);
    lv_obj_set_style_anim_duration(sw, 120, 0);
    controls_switch_set(sw, on);
    return sw;
}

void controls_switch_set(lv_obj_t *sw, bool on)
{
    if (controls_switch_on(sw) != on) {
        lv_obj_set_state(sw, LV_STATE_CHECKED, on);
    }
}

bool controls_switch_on(const lv_obj_t *sw)
{
    return lv_obj_has_state(sw, LV_STATE_CHECKED);
}

/* ---- choice bar: its user data is the chosen index ---- */

static void show_choice(lv_obj_t *choice, int chosen)
{
    lv_obj_set_user_data(choice, (void *)(intptr_t)chosen);
    for (uint32_t i = 0; i < lv_obj_get_child_count(choice); i++) {
        lv_obj_t *part = lv_obj_get_child(choice, (int32_t)i);
        bool on = (int)i == chosen;
        lv_obj_set_style_bg_opa(part, on ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        text_set_color(lv_obj_get_child(part, 0), on ? STYLE_TEXT : STYLE_QUIET);
    }
}

static void choice_cb(lv_event_t *e)
{
    lv_obj_t *part = lv_event_get_current_target_obj(e), *choice = lv_obj_get_parent(part);
    int index = (int)lv_obj_get_index(part);
    if (index != controls_choice_get(choice)) {
        show_choice(choice, index);
        lv_obj_send_event(choice, LV_EVENT_VALUE_CHANGED, nullptr);
    }
}

lv_obj_t *controls_choice(lv_obj_t *parent, const char *const *options, int count, int chosen)
{
    lv_obj_t *choice = box(parent, LV_SIZE_CONTENT, GRID_BUTTON_H);
    fill(choice, STYLE_CHOICE, GRID_CONTROL_RADIUS, 0);
    lv_obj_set_style_pad_hor(choice, INSET, 0);
    in_a_row(choice, 0, LV_FLEX_ALIGN_START);
    for (int i = 0; i < count; i++) {
        lv_obj_t *part = box(choice, LV_SIZE_CONTENT, GRID_BUTTON_H - 2 * INSET);
        fill(part, STYLE_CHOICE_CHOSEN, GRID_CONTROL_RADIUS - INSET, 0);
        lv_obj_set_style_pad_hor(part, 18, 0);
        lv_obj_set_ext_click_area(part, INSET);
        lv_obj_add_event_cb(part, choice_cb, LV_EVENT_CLICKED, nullptr);
        in_a_row(part, 0, LV_FLEX_ALIGN_CENTER);
        text_create(part, STYLE_LABEL, STYLE_QUIET, options[i]);
    }
    show_choice(choice, chosen);
    return choice;
}

void controls_choice_set(lv_obj_t *choice, int chosen)
{
    if (chosen != controls_choice_get(choice)) {
        show_choice(choice, chosen);
    }
}

int controls_choice_get(const lv_obj_t *choice)
{
    return (int)(intptr_t)lv_obj_get_user_data((lv_obj_t *)choice);
}

/* ---- slider ---- */

static void lowest_cb(lv_event_t *e)
{
    lv_obj_t *slider = lv_event_get_current_target_obj(e);
    int lowest = (int)(intptr_t)lv_event_get_user_data(e);
    if (lv_slider_get_value(slider) < lowest) {
        lv_slider_set_value(slider, lowest, LV_ANIM_OFF);
    }
}

lv_obj_t *controls_slider(lv_obj_t *parent, int w, int h, int lowest, int percent)
{
    lv_obj_t *slider = lv_slider_create(parent);
    lv_obj_remove_style_all(slider);
    lv_obj_set_size(slider, w, h);
    fill(slider, STYLE_CHOICE, h / 2, 0);
    fill(slider, STYLE_TEXT, h / 2, LV_PART_INDICATOR);
    lv_obj_set_ext_click_area(slider, INSET);
    lv_slider_set_range(slider, 0, 100);
    lv_slider_set_value(slider, LV_MAX(percent, lowest), LV_ANIM_OFF);
    lv_obj_add_event_cb(slider, lowest_cb, LV_EVENT_VALUE_CHANGED, (void *)(intptr_t)lowest);   /* before the page's own */
    return slider;
}

void controls_slider_set(lv_obj_t *slider, int percent)
{
    if (lv_slider_get_value(slider) != percent) {
        lv_slider_set_value(slider, percent, LV_ANIM_OFF);
    }
}

int controls_slider_get(const lv_obj_t *slider)
{
    return (int)lv_slider_get_value(slider);
}

/* ---- bar: a track and its fill. Not an lv_bar, which stretches the colours over the whole track. ---- */

lv_obj_t *controls_bar(lv_obj_t *parent, int w, int percent, style_ramp_t color)
{
    lv_obj_t *bar = box(parent, w, BAR_H);
    lv_obj_set_clickable(bar, false);
    fill(bar, STYLE_TRACK, BAR_H / 2, 0);
    lv_obj_t *part = box(bar, 0, BAR_H);
    lv_obj_set_clickable(part, false);
    fill(part, color.from, BAR_H / 2, 0);
    lv_obj_set_style_bg_grad_dir(part, LV_GRAD_DIR_HOR, 0);
    lv_obj_set_style_bg_grad_color(part, color.to, 0);
    controls_bar_set(bar, percent, color);
    return bar;
}

void controls_bar_set_height(lv_obj_t *bar, int h)
{
    lv_obj_t *part = lv_obj_get_child(bar, 0);
    lv_obj_set_height(bar, h);
    lv_obj_set_height(part, h);
    lv_obj_set_style_radius(bar, h / 2, 0);
    lv_obj_set_style_radius(part, h / 2, 0);
}

void controls_bar_set(lv_obj_t *bar, int percent, style_ramp_t color)
{
    lv_obj_t *part = lv_obj_get_child(bar, 0);
    int32_t w = lv_pct(LV_CLAMP(0, percent, 100));
    if (lv_obj_get_style_width(part, 0) != w) {
        lv_obj_set_width(part, w);
    }
    if (!lv_color_eq(lv_obj_get_style_bg_color(part, 0), color.from) || !lv_color_eq(lv_obj_get_style_bg_grad_color(part, 0), color.to)) {
        lv_obj_set_style_bg_color(part, color.from, 0);
        lv_obj_set_style_bg_grad_color(part, color.to, 0);
    }
}

/* ---- rows ---- */

static void row_cb(lv_event_t *e)
{
    lv_obj_t *row = lv_event_get_current_target_obj(e);
    lv_obj_t *sw = child_of(controls_row_slot(row), &lv_switch_class);
    if (sw != nullptr && !lv_obj_has_state(sw, LV_STATE_DISABLED)) {
        controls_switch_set(sw, !controls_switch_on(sw));
        lv_obj_send_event(sw, LV_EVENT_VALUE_CHANGED, nullptr);
    }
}

lv_obj_t *controls_row(lv_obj_t *parent, int w, const char *name, const char *note)
{
    lv_obj_t *row = box(parent, w, ROW_H);
    in_a_row(row, 20, LV_FLEX_ALIGN_START);
    lv_obj_add_event_cb(row, row_cb, LV_EVENT_CLICKED, nullptr);
    lv_obj_t *words = box(row, 0, LV_SIZE_CONTENT);
    lv_obj_set_clickable(words, false);
    lv_obj_set_flex_grow(words, 1);
    lv_obj_set_flex_flow(words, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(words, NOTE_STEP - lv_font_get_line_height(STYLE_BODY.font), 0);
    text_limit(text_create(words, STYLE_BODY, STYLE_TEXT, name), lv_pct(100));
    if (note != nullptr) {
        text_limit(text_create(words, STYLE_BODY, STYLE_QUIET, note), lv_pct(100));
    }
    lv_obj_t *slot = box(row, LV_SIZE_CONTENT, ROW_H);
    lv_obj_set_clickable(slot, false);
    in_a_row(slot, 14, LV_FLEX_ALIGN_END);
    return row;
}

lv_obj_t *controls_row_slot(lv_obj_t *row)
{
    return lv_obj_get_child(row, 1);
}

lv_obj_t *controls_row_note(lv_obj_t *row)
{
    return lv_obj_get_child(lv_obj_get_child(row, 0), 1);
}

lv_obj_t *controls_list_row(lv_obj_t *parent, int w, int h, int icon, const char *name)
{
    lv_obj_t *row = box(parent, w, h);
    fill(row, STYLE_ROW_CHOSEN, GRID_ROW_RADIUS, 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_hor(row, 12, 0);
    in_a_row(row, 14, LV_FLEX_ALIGN_START);
    if (icon != CONTROLS_NO_ICON) {
        icon_create(row, (icon_t)icon, STYLE_ICON_24, STYLE_QUIET);
    }
    lv_obj_t *label = text_create(row, STYLE_BODY, STYLE_TEXT, name);
    text_limit(label, w - 24 - (icon != CONTROLS_NO_ICON ? 38 : 0));
    return row;
}

void controls_list_row_set_chosen(lv_obj_t *row, bool chosen)
{
    lv_opa_t opa = chosen ? LV_OPA_COVER : LV_OPA_TRANSP;
    if (lv_obj_get_style_bg_opa(row, 0) != opa) {
        lv_obj_set_style_bg_opa(row, opa, 0);
    }
    lv_obj_t *icon = child_of(row, &lv_image_class);
    if (icon != nullptr) {
        icon_set_color(icon, chosen ? STYLE_TEXT : STYLE_QUIET);
    }
}

lv_obj_t *controls_dot(lv_obj_t *parent, int size)
{
    lv_obj_t *dot = lv_obj_create(parent);
    lv_obj_remove_style_all(dot);
    lv_obj_set_clickable(dot, false);
    lv_obj_set_scrollable(dot, false);
    lv_obj_set_size(dot, size, size);
    lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
    lv_obj_set_hidden(dot, true);
    return dot;
}

void controls_dot_set(lv_obj_t *dot, bool shown, lv_color_t color)
{
    if (shown && !lv_color_eq(lv_obj_get_style_bg_color(dot, 0), color)) {
        lv_obj_set_style_bg_color(dot, color, 0);
    }
    if (lv_obj_is_hidden(dot) == shown) {
        lv_obj_set_hidden(dot, !shown);
    }
}
