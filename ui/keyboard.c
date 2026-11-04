#include "keyboard.h"

#include <ctype.h>

#include "assets.h"
#include "theme.h"

#define KEY_H       62
#define KEY_GAP     6
#define COL_GO_ICON lv_color_hex(0x06101C)

typedef enum : uint8_t { K_CHAR, K_FIXED, K_SHIFT, K_BKSP, K_SYM, K_GO } kind_t;

/* The 26 movable keys, row by row (10, 9, 7), on the letter layer and on the symbol layer. */
static const char LETTERS[] = "qwertyuiopasdfghjklzxcvbnm";
static const char SYMBOLS[] = "1234567890-'()&/:;+#@!?\"*=";

static lv_obj_t *box(lv_obj_t *parent, int x, int y, int w, int h)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_scrollable(o, false);
    lv_obj_set_clickable(o, false);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    return o;
}

static char key_char(const keyboard_t *kb, int i)
{
    if (kb->keys[i].kind == K_FIXED) {
        return kb->keys[i].ch;
    }
    char c = kb->symbols ? SYMBOLS[kb->keys[i].slot] : LETTERS[kb->keys[i].slot];
    return kb->cfg.shift_labels && kb->shift && !kb->symbols ? (char)toupper((unsigned char)c) : c;
}

static void relabel(keyboard_t *kb)
{
    for (int i = 0; i < kb->count; i++) {
        if (kb->keys[i].kind == K_CHAR) {
            char s[2] = {key_char(kb, i), '\0'};
            lv_label_set_text(kb->keys[i].label, s);
        } else if (kb->keys[i].kind == K_SYM) {
            lv_label_set_text(kb->keys[i].label, kb->symbols ? "abc" : "?123");
        } else if (kb->keys[i].kind == K_SHIFT) {
            lv_obj_set_style_image_recolor(kb->keys[i].img,
                                           kb->symbols ? COL_FAINT : (kb->shift ? COL_COOL : kb->cfg.text), 0);
        }
    }
}

static void key_clicked(lv_event_t *e)
{
    keyboard_t *kb = lv_obj_get_user_data(lv_event_get_target_obj(e));
    int index = (int)(intptr_t)lv_event_get_user_data(e);
    if (kb->busy) {
        return;
    }
    switch (kb->keys[index].kind) {
    case K_CHAR:
    case K_FIXED:
        if (kb->cfg.on_char != nullptr) {
            kb->cfg.on_char(key_char(kb, index), kb->cfg.user);
        }
        break;
    case K_BKSP:
        if (kb->cfg.on_back != nullptr) {
            kb->cfg.on_back(kb->cfg.user);
        }
        break;
    case K_SHIFT:
        if (!kb->symbols) {
            keyboard_set_shift(kb, !kb->shift);
        }
        break;
    case K_SYM:
        kb->symbols = !kb->symbols;
        relabel(kb);
        break;
    case K_GO:
        if (kb->cfg.on_go != nullptr) {
            kb->cfg.on_go(kb->cfg.user);
        }
        break;
    }
}

/* A key that takes `grow` units of its row's width; returns its index. */
static int make_key(keyboard_t *kb, lv_obj_t *row, kind_t kind, int slot, char ch, int grow, bool dim_bg)
{
    int i = kb->count++;
    kb->keys[i].kind = kind;
    kb->keys[i].slot = (uint8_t)slot;
    kb->keys[i].ch = ch;
    lv_obj_t *o = kb->keys[i].obj = box(row, 0, 0, 0, KEY_H);
    lv_obj_set_flex_grow(o, (uint8_t)grow);
    lv_obj_set_style_radius(o, 8, 0);
    lv_obj_set_style_bg_color(o, kind == K_GO ? COL_COOL : kb->cfg.text, 0);
    lv_obj_set_style_bg_opa(o, kind == K_GO ? LV_OPA_COVER : (dim_bg ? 10 : 20), 0);   /* 4 and 8 percent */
    lv_obj_set_style_bg_opa(o, kind == K_GO ? LV_OPA_80 : 60, LV_STATE_PRESSED);
    lv_obj_set_clickable(o, true);
    lv_obj_set_user_data(o, kb);
    lv_obj_add_event_cb(o, key_clicked, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    return i;
}

static void key_text(keyboard_t *kb, int i, const lv_font_t *font, lv_color_t color)
{
    lv_obj_t *l = kb->keys[i].label = lv_label_create(kb->keys[i].obj);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_label_set_text(l, "");
    lv_obj_center(l);
}

static void key_icon(keyboard_t *kb, int i, icon_t id, lv_color_t color)
{
    lv_obj_t *img = kb->keys[i].img = lv_image_create(kb->keys[i].obj);
    lv_image_set_src(img, icons_24[id]);
    lv_obj_set_style_image_recolor(img, color, 0);
    lv_obj_set_style_image_recolor_opa(img, LV_OPA_COVER, 0);
    lv_obj_center(img);
}

static lv_obj_t *key_row(keyboard_t *kb, int index, int pad)
{
    lv_obj_t *r = box(kb->obj, 0, index * (KEY_H + KEY_GAP), KEYBOARD_WIDTH, KEY_H);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(r, KEY_GAP, 0);
    lv_obj_set_style_pad_hor(r, pad, 0);
    return r;
}

/* One of the two fixed keys beside the space bar. */
static void fixed_key(keyboard_t *kb, lv_obj_t *row, char ch)
{
    int i = make_key(kb, row, K_FIXED, 0, ch, 2, false);
    char s[2] = {ch, '\0'};
    key_text(kb, i, kb->cfg.key_font, kb->cfg.text);
    lv_label_set_text(kb->keys[i].label, s);
}

lv_obj_t *keyboard_build(keyboard_t *kb, lv_obj_t *parent, int x, int y, const keyboard_cfg_t *cfg)
{
    *kb = (keyboard_t){.cfg = *cfg};
    kb->obj = box(parent, x, y, KEYBOARD_WIDTH, KEYBOARD_HEIGHT);

    static const int row_len[3] = {10, 9, 7};
    int slot = 0;
    for (int r = 0; r < 3; r++) {
        lv_obj_t *row = key_row(kb, r, r == 1 ? 58 : 0);
        if (r == 2) {   /* shift and backspace are 1.5 against a letter's 1: units of 3 and 2 */
            key_icon(kb, make_key(kb, row, K_SHIFT, 0, 0, 3, false), ICON_SHIFT, cfg->text);
        }
        for (int i = 0; i < row_len[r]; i++, slot++) {
            key_text(kb, make_key(kb, row, K_CHAR, slot, 0, 2, false), cfg->key_font, cfg->text);
        }
        if (r == 2) {
            key_icon(kb, make_key(kb, row, K_BKSP, 0, 0, 3, false), ICON_BKSP, cfg->text);
        }
    }

    /* Bottom row: ?123, a fixed key, space, a fixed key, check, in the mockup's 1.5 : 1 : 5 : 1 : 1.5. */
    lv_obj_t *row = key_row(kb, 3, 0);
    key_text(kb, make_key(kb, row, K_SYM, 0, 0, 3, true), cfg->small_font, cfg->dim);
    fixed_key(kb, row, cfg->before_space);
    (void)make_key(kb, row, K_FIXED, 0, ' ', 10, true);
    fixed_key(kb, row, cfg->after_space);
    key_icon(kb, make_key(kb, row, K_GO, 0, 0, 3, false), ICON_CHECK, COL_GO_ICON);
    relabel(kb);
    return kb->obj;
}

void keyboard_reset(keyboard_t *kb)
{
    kb->symbols = false;
    relabel(kb);
}

void keyboard_set_shift(keyboard_t *kb, bool shift)
{
    kb->shift = shift;
    relabel(kb);
}

bool keyboard_shift(const keyboard_t *kb)
{
    return kb->shift;
}

void keyboard_set_busy(keyboard_t *kb, bool busy)
{
    kb->busy = busy;
    lv_obj_set_style_opa(kb->obj, busy ? LV_OPA_40 : LV_OPA_COVER, 0);   /* like the Wi-Fi screen while it connects */
}
