#include "text.h"

#include <string.h>

lv_obj_t *text_create(lv_obj_t *parent, style_text_t style, lv_color_t color, const char *text)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_obj_set_style_text_font(label, style.font, 0);
    lv_obj_set_style_text_letter_space(label, style.spacing, 0);
    lv_obj_set_style_text_color(label, color, 0);
    lv_label_set_text(label, text);
    return label;
}

/* LVGL writes the dots of a cut text into the text itself, so what the label holds cannot be compared with the new text.
 * Such a label keeps a number made from its whole text instead (FNV-1a). */
static void *mark_of(const char *text)
{
    uint32_t h = 2166136261u;
    for (; *text != '\0'; text++) {
        h = (h ^ (uint8_t)*text) * 16777619u;
    }
    return (void *)(uintptr_t)h;
}

void text_set(lv_obj_t *label, const char *text)
{
    if (lv_label_get_long_mode(label) == LV_LABEL_LONG_MODE_DOTS) {
        void *mark = mark_of(text);
        if (lv_obj_get_user_data(label) != mark) {
            lv_obj_set_user_data(label, mark);
            lv_label_set_text(label, text);
        }
    } else if (strcmp(lv_label_get_text(label), text) != 0) {
        lv_label_set_text(label, text);
    }
}

void text_set_color(lv_obj_t *label, lv_color_t color)
{
    if (!lv_color_eq(lv_obj_get_style_text_color(label, 0), color)) {
        lv_obj_set_style_text_color(label, color, 0);
    }
}

void text_place(lv_obj_t *label, int x, int baseline, lv_text_align_t align)
{
    const lv_font_t *font = lv_obj_get_style_text_font(label, 0);
    int32_t y = baseline - (lv_font_get_line_height(font) - font->base_line);
    lv_obj_set_style_text_align(label, align, 0);
    /* The label is as wide as its text, so a shift by its own width keeps the middle or the right end in place. */
    lv_obj_set_style_translate_x(label, align == LV_TEXT_ALIGN_RIGHT    ? lv_pct(-100)
                                        : align == LV_TEXT_ALIGN_CENTER ? lv_pct(-50)
                                                                        : 0, 0);
    lv_obj_set_pos(label, x, y);
}

lv_obj_t *text_at(lv_obj_t *parent, int x, int baseline, lv_text_align_t align, style_text_t style, lv_color_t color)
{
    lv_obj_t *label = text_create(parent, style, color, "");
    text_place(label, x, baseline, align);
    return label;
}

void text_limit(lv_obj_t *label, int w)
{
    lv_obj_set_user_data(label, mark_of(lv_label_get_text(label)));
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_style_max_width(label, w, 0);
    /* The dots need a fixed height, or the label grows a second line instead. */
    lv_obj_set_height(label, lv_font_get_line_height(lv_obj_get_style_text_font(label, 0)));
}

int text_width(style_text_t style, const char *text)
{
    int width = 0;
    for (const char *p = text; *p != '\0'; p++) {
        width += (int)lv_font_get_glyph_width(style.font, (uint8_t)p[0], (uint8_t)p[1]) + style.spacing;
    }
    return width;
}

static const lv_image_dsc_t *source(icon_t icon, style_icon_t size)
{
    switch (size) {
    case STYLE_ICON_36: return icons_36[icon];
    case STYLE_ICON_72: return icons_72[icon];
    default: return icons_24[icon];
    }
}

lv_obj_t *icon_create(lv_obj_t *parent, icon_t icon, style_icon_t size, lv_color_t color)
{
    lv_obj_t *image = lv_image_create(parent);
    lv_image_set_src(image, source(icon, size));
    lv_obj_set_style_image_recolor(image, color, 0);
    lv_obj_set_style_image_recolor_opa(image, LV_OPA_COVER, 0);
    return image;
}

void icon_set(lv_obj_t *image, icon_t icon, style_icon_t size)
{
    const lv_image_dsc_t *src = source(icon, size);
    if (lv_image_get_src(image) != src) {
        lv_image_set_src(image, src);
    }
}

void icon_set_color(lv_obj_t *image, lv_color_t color)
{
    if (!lv_color_eq(lv_obj_get_style_image_recolor(image, 0), color)) {
        lv_obj_set_style_image_recolor(image, color, 0);
    }
}
