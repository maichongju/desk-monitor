/* A field to type in, over the keyboard: an icon, the text with its cursor, and for a password an eye that shows it. The
 * block under it is the page's. The owner keeps the text; what the field shows is in its own buffer, never in a copy that
 * LVGL makes, so that text_field_forget() leaves nothing of a password behind. Only the "ui" task may call these. */
#ifndef UI_TEXT_FIELD_H
#define UI_TEXT_FIELD_H

#include "layout.h"
#include "style.h"

#ifdef __cplusplus
extern "C" {
#endif

constexpr int TEXT_FIELD_H = 72;

typedef struct {
    lv_obj_t *box;       /* as large as the field: listen for LV_EVENT_CLICKED */
    lv_obj_t *words, *hint, *caret;
    lv_obj_t *eye;       /* what to tap, or nullptr: listen for LV_EVENT_CLICKED */
    char      shown[200];
} text_field_t;

/* `hint` stands in an empty field while it is not typed in; nullptr for none. */
void text_field_create(text_field_t *f, lv_obj_t *parent, layout_rect_t at, icon_t icon, const char *hint, bool eye);
void text_field_set_place(text_field_t *f, layout_rect_t at);

/* `secret` shows dots. `active`: the keyboard types here. The end of a long text is what shows. */
void text_field_show(text_field_t *f, const char *text, bool secret, bool active);

void text_field_forget(text_field_t *f);

#ifdef __cplusplus
}
#endif
#endif
