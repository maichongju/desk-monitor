/* The on-screen keyboard shared by the city search and the Add stock screen (docs/mockups/settings.html and
 * stocks.html, ".kb"): four rows of 62 px keys across 1208 px, letters or symbols, a shift key, backspace and a
 * check key. It types nothing itself: it reports keys to its owner, which keeps the text. Only the "ui" task may
 * call these (LVGL is single threaded). */
#ifndef KEYBOARD_H
#define KEYBOARD_H

#include "lvgl.h"
#include "theme.h"

#ifdef __cplusplus
extern "C" {
#endif

constexpr int KEYBOARD_WIDTH = 1208;
constexpr int KEYBOARD_HEIGHT = 4 * 62 + 3 * 6;
constexpr int KEYBOARD_KEYS = 26 + 7;   /* the 26 movable keys + shift, backspace, ?123, two fixed, space, go */

typedef struct keyboard keyboard_t;

typedef struct {
    const lv_font_t *key_font;     /* letters and the two fixed keys */
    const lv_font_t *small_font;   /* the "?123" and "abc" key */
    int              icon_px;      /* shift, backspace and check: 24 or 26 */
    lv_color_t       text, dim;    /* key text, and the dim "?123" */
    char             before_space, after_space;   /* the two fixed keys either side of the space bar */
    bool             shift_labels; /* shift changes the letters on the keys (and the characters sent) to capitals */
    void           (*on_char)(char c, void *user);   /* a character key, with the layer and shift applied */
    void           (*on_back)(void *user);
    void           (*on_go)(void *user);             /* the check key */
    void            *user;
} keyboard_cfg_t;

struct keyboard {
    keyboard_cfg_t cfg;
    lv_obj_t      *obj;
    struct {
        uint8_t    kind;
        uint8_t    slot;
        char       ch;
        lv_obj_t  *obj, *label, *img;
    } keys[KEYBOARD_KEYS];
    int  count;
    bool shift, symbols, busy;
};

/* Builds the keys at (`x`, `y`) in `parent` and returns the keyboard's object. `kb` must outlive the UI. */
lv_obj_t *keyboard_build(keyboard_t *kb, lv_obj_t *parent, int x, int y, const keyboard_cfg_t *cfg);

/* Back to letters; the shift state is the owner's to set. */
void keyboard_reset(keyboard_t *kb);

/* The shift key's state. With `shift_labels` it also changes what the keys show and send; without, it is only
 * the colour of the key and the owner reads it. Tapping the key toggles it. */
void keyboard_set_shift(keyboard_t *kb, bool shift);
bool keyboard_shift(const keyboard_t *kb);

/* While busy the keys are dimmed and do nothing (a search is running). */
void keyboard_set_busy(keyboard_t *kb, bool busy);

#ifdef __cplusplus
}
#endif
#endif
