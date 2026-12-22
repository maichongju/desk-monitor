#include "keyboard.h"

#include "layout.h"
#include "style.h"
#include "text.h"

typedef enum : uint8_t { KEY_CHAR, KEY_FIXED, KEY_SHIFT, KEY_BACK, KEY_SIGNS, KEY_GO } kind_t;

constexpr int ROW_STEP = 75;
constexpr int KEY_GAP = 8;
constexpr int INSET = 62;            /* at both ends of a row without side keys */

/* A row's keys share its width in these parts. */
constexpr int LETTER_PART = 2;
constexpr int SIDE_PART = 3;
constexpr int SPACE_PART = 10;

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

/* ---- what the keys show ---- */

static bool signs(const keyboard_t *kb)
{
    return kb->layer != KEYS_LETTERS && kb->layer != KEYS_CAPITALS;
}

static void show_shift(keyboard_t *kb, int i)
{
    bool on = kb->layer == KEYS_CAPITALS;
    lv_obj_set_style_bg_color(kb->keys[i].obj, on ? STYLE_KEY_SHIFT_ON : STYLE_KEY_SIDE, 0);
    lv_obj_set_hidden(kb->keys[i].icon, signs(kb));
    lv_obj_set_hidden(kb->keys[i].label, !signs(kb));
    text_set(kb->keys[i].label, kb->layer == KEYS_MORE_SIGNS ? "2 / 2" : "1 / 2");
}

static void show_layer(keyboard_t *kb, keys_layer_t layer)
{
    kb->layer = layer;
    for (int i = 0; i < kb->count; i++) {
        if (kb->keys[i].kind == KEY_CHAR) {
            char c = keys_char(layer, kb->keys[i].place);
            if (lv_obj_is_hidden(kb->keys[i].obj) != (c == '\0')) {   /* the others of its row take the room */
                lv_obj_set_hidden(kb->keys[i].obj, c == '\0');
            }
            text_set(kb->keys[i].label, (const char[]){c, '\0'});
        } else if (kb->keys[i].kind == KEY_SHIFT) {
            show_shift(kb, i);
        } else if (kb->keys[i].kind == KEY_SIGNS) {
            text_set(kb->keys[i].label, signs(kb) ? "abc" : kb->cfg.symbols ? "123" : "?123");
        }
    }
}

/* ---- touches ---- */

static void shift_tapped(keyboard_t *kb)
{
    static const keys_layer_t OTHER[KEYS_LAYER_COUNT] = {[KEYS_LETTERS] = KEYS_CAPITALS, [KEYS_CAPITALS] = KEYS_LETTERS,
                                                         [KEYS_SIGNS] = KEYS_MORE_SIGNS, [KEYS_MORE_SIGNS] = KEYS_SIGNS};
    show_layer(kb, OTHER[kb->layer]);
}

static void signs_tapped(keyboard_t *kb)
{
    if (kb->cfg.symbols) {
        show_layer(kb, signs(kb) ? KEYS_CAPITALS : KEYS_STOCK_SIGNS);
    } else {
        show_layer(kb, signs(kb) ? KEYS_LETTERS : KEYS_SIGNS);
    }
}

static void clicked(lv_event_t *e)
{
    keyboard_t *kb = lv_obj_get_user_data(lv_event_get_target_obj(e));
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (kb->busy) {
        return;
    }
    switch ((kind_t)kb->keys[i].kind) {
    case KEY_CHAR:
        kb->cfg.on_char(keys_char(kb->layer, kb->keys[i].place), kb->cfg.user);
        break;
    case KEY_FIXED:
        kb->cfg.on_char(kb->keys[i].ch, kb->cfg.user);
        break;
    case KEY_SHIFT:
        shift_tapped(kb);
        break;
    case KEY_BACK:
        kb->cfg.on_back(kb->cfg.user);
        break;
    case KEY_SIGNS:
        signs_tapped(kb);
        break;
    case KEY_GO:
        kb->cfg.on_go(kb->cfg.user);
        break;
    }
}

/* ---- build ---- */

static int add_key(keyboard_t *kb, lv_obj_t *row, kind_t kind, int parts, lv_color_t color)
{
    int i = kb->count++;
    lv_obj_t *key = box(row, 0, 0, 0, GRID_KEY_H);
    kb->keys[i].kind = kind;
    kb->keys[i].obj = key;
    lv_obj_set_flex_grow(key, (uint8_t)parts);
    lv_obj_set_style_radius(key, GRID_ROW_RADIUS, 0);
    lv_obj_set_style_bg_color(key, color, 0);
    lv_obj_set_style_bg_opa(key, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(key, lv_color_mix(STYLE_TEXT, color, LV_OPA_20), LV_STATE_PRESSED);
    lv_obj_set_clickable(key, true);
    lv_obj_set_user_data(key, kb);
    lv_obj_add_event_cb(key, clicked, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    return i;
}

static void add_label(keyboard_t *kb, int i, style_text_t style, const char *text)
{
    kb->keys[i].label = text_create(kb->keys[i].obj, style, STYLE_TEXT, text);
    lv_obj_center(kb->keys[i].label);
}

static void add_icon(keyboard_t *kb, int i, icon_t icon)
{
    kb->keys[i].icon = icon_create(kb->keys[i].obj, icon, STYLE_ICON_24, STYLE_TEXT);
    lv_obj_center(kb->keys[i].icon);
}

static lv_obj_t *add_row(keyboard_t *kb, int i, bool inset)
{
    lv_obj_t *row = box(kb->obj, 0, i * ROW_STEP, GRID_W, GRID_KEY_H);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(row, KEY_GAP, 0);
    lv_obj_set_style_pad_hor(row, inset ? INSET : 0, 0);
    return row;
}

static void add_fixed(keyboard_t *kb, lv_obj_t *row, char ch, int parts)
{
    int i = add_key(kb, row, KEY_FIXED, parts, STYLE_KEY);
    kb->keys[i].ch = ch;
    add_label(kb, i, STYLE_TITLE, (const char[]){ch, '\0'});
}

void keyboard_build(keyboard_t *kb, lv_obj_t *parent, int x, int y, const keyboard_cfg_t *cfg)
{
    *kb = (keyboard_t){.cfg = *cfg};
    kb->obj = box(parent, x, y, GRID_W, 3 * ROW_STEP + GRID_KEY_H);
    int place = 0;
    for (int r = 0; r < 3; r++) {
        lv_obj_t *row = add_row(kb, r, r == 1 || (r == 2 && cfg->symbols));
        if (r == 2 && !cfg->symbols) {
            int shift = add_key(kb, row, KEY_SHIFT, SIDE_PART, STYLE_KEY_SIDE);
            add_icon(kb, shift, ICON_SHIFT);
            add_label(kb, shift, STYLE_BODY, "");
        }
        for (int k = 0; k < KEYS_ROWS[r]; k++, place++) {
            int i = add_key(kb, row, KEY_CHAR, LETTER_PART, STYLE_KEY);
            kb->keys[i].place = (uint8_t)place;
            add_label(kb, i, STYLE_TITLE, "");
        }
        if (r == 2) {
            add_icon(kb, add_key(kb, row, KEY_BACK, SIDE_PART, STYLE_KEY_SIDE), ICON_BKSP);
        }
    }
    lv_obj_t *row = add_row(kb, 3, false);
    add_label(kb, add_key(kb, row, KEY_SIGNS, SIDE_PART, STYLE_KEY_SIDE), STYLE_BODY, "");
    add_fixed(kb, row, cfg->symbols ? '.' : KEYS_BEFORE_SPACE, LETTER_PART);
    add_fixed(kb, row, ' ', SPACE_PART);
    add_fixed(kb, row, cfg->symbols ? '-' : KEYS_AFTER_SPACE, LETTER_PART);
    add_icon(kb, add_key(kb, row, KEY_GO, SIDE_PART, STYLE_MAIN), ICON_CHECK);
    show_layer(kb, cfg->symbols ? KEYS_CAPITALS : KEYS_LETTERS);
}

void keyboard_set_shift(keyboard_t *kb, bool shift)
{
    if (!signs(kb) && !kb->cfg.symbols && (kb->layer == KEYS_CAPITALS) != shift) {
        show_layer(kb, shift ? KEYS_CAPITALS : KEYS_LETTERS);
    }
}

void keyboard_set_busy(keyboard_t *kb, bool busy)
{
    if (kb->busy != busy) {
        kb->busy = busy;
        lv_obj_set_style_opa(kb->obj, busy ? LV_OPA_40 : LV_OPA_COVER, 0);
    }
}
