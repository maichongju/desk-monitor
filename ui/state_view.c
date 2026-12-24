#include "state_view.h"

#include "controls.h"
#include "text.h"

constexpr int MESSAGE_PAD = 60;

lv_obj_t *state_view_old(lv_obj_t *parent, const char *text)
{
    lv_obj_t *note = lv_obj_create(parent);
    lv_obj_remove_style_all(note);
    lv_obj_set_clickable(note, false);
    lv_obj_set_size(note, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(note, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(note, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(note, 8, 0);
    icon_create(note, ICON_CLOCK, STYLE_ICON_24, STYLE_WARNING);
    text_create(note, STYLE_BODY, STYLE_WARNING, "");
    state_view_old_set(note, text);
    return note;
}

void state_view_old_set(lv_obj_t *note, const char *text)
{
    lv_obj_set_hidden(note, text == nullptr);
    if (text != nullptr) {
        text_set(lv_obj_get_child(note, 1), text);
    }
}

static lv_obj_t *area(lv_obj_t *parent, layout_rect_t at)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_set_scrollable(obj, false);
    lv_obj_set_clickable(obj, false);
    lv_obj_set_pos(obj, at.x, at.y);
    lv_obj_set_size(obj, at.w, at.h);
    return obj;
}

lv_obj_t *state_view_message(lv_obj_t *parent, const state_view_message_t *m)
{
    lv_obj_t *view = area(parent, m->at);
    int middle = m->at.h / 2, room = m->at.w - 2 * MESSAGE_PAD;
    lv_obj_t *side = nullptr;
    if (m->button != nullptr) {
        side = controls_button(view, CONTROLS_MAIN, CONTROLS_NO_ICON, m->button);
        lv_obj_align(side, LV_ALIGN_RIGHT_MID, -MESSAGE_PAD, 0);
        if (m->on_click != nullptr) {
            lv_obj_add_event_cb(side, m->on_click, LV_EVENT_CLICKED, m->user);
        }
    } else if (m->icon >= 0) {
        side = icon_create(view, (icon_t)m->icon, STYLE_ICON_72, STYLE_QUIET);
        lv_obj_align(side, LV_ALIGN_RIGHT_MID, -MESSAGE_PAD - 26, 0);
    }
    if (side != nullptr) {
        lv_obj_update_layout(side);
        room = lv_obj_get_x(side) - MESSAGE_PAD - 24;
    }
    lv_obj_t *sentence = text_create(view, STYLE_VALUE, STYLE_TEXT, m->sentence);
    text_limit(sentence, room);
    text_place(sentence, MESSAGE_PAD, middle + 5, LV_TEXT_ALIGN_LEFT);
    lv_obj_t *hint = text_create(view, STYLE_BODY, STYLE_QUIET, m->hint);
    text_limit(hint, room);
    text_place(hint, MESSAGE_PAD, middle + 51, LV_TEXT_ALIGN_LEFT);
    return view;
}

lv_obj_t *state_view_nothing(lv_obj_t *parent, layout_rect_t at, const char *sentence, const char *hint)
{
    lv_obj_t *view = area(parent, at);
    text_place(text_create(view, STYLE_SHORT, STYLE_TEXT, sentence), at.w / 2, at.h / 2 - 3, LV_TEXT_ALIGN_CENTER);
    text_place(text_create(view, STYLE_BODY, STYLE_QUIET, hint), at.w / 2, at.h / 2 + 42, LV_TEXT_ALIGN_CENTER);
    return view;
}
