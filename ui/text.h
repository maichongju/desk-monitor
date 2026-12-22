/* Text and icons, the two parts everything else is made of. A setter compares first, so calling it with the same value on
 * every refresh draws nothing. Only the "ui" task may call these. */
#ifndef TEXT_H
#define TEXT_H

#include "style.h"

#ifdef __cplusplus
extern "C" {
#endif

/* One line of text in one of the nine styles, as wide as its words, so it never wraps. Place it with text_place(), or lv_obj_align(). */
lv_obj_t *text_create(lv_obj_t *parent, style_text_t style, lv_color_t color, const char *text);

void text_set(lv_obj_t *label, const char *text);
void text_set_color(lv_obj_t *label, lv_color_t color);

/* Puts the line the letters stand on at `baseline`. `x` is the left end, the middle or the right end, as `align` says
 * (LV_TEXT_ALIGN_LEFT, _CENTER or _RIGHT); it stays there when the text changes. Different sizes on one baseline line up. */
void text_place(lv_obj_t *label, int x, int baseline, lv_text_align_t align);

/* Both at once: an empty text at its place, for a page that fills it later. */
lv_obj_t *text_at(lv_obj_t *parent, int x, int baseline, lv_text_align_t align, style_text_t style, lv_color_t color);

/* Text that can be long: at most `w` pixels wide, cut with an ellipsis. Call it once, right after text_create(); it uses
 * the label's user data. */
void text_limit(lv_obj_t *label, int w);

/* How wide `text` is in this style, before there is a label. Plain letters only. */
int text_width(style_text_t style, const char *text);

/* A single-colour icon, 24, 36 or 72 px. */
lv_obj_t *icon_create(lv_obj_t *parent, icon_t icon, style_icon_t size, lv_color_t color);

void icon_set(lv_obj_t *image, icon_t icon, style_icon_t size);
void icon_set_color(lv_obj_t *image, lv_color_t color);

#ifdef __cplusplus
}
#endif
#endif
