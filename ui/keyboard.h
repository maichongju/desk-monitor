/* The on-screen keyboard (docs/v2-guide.md, sections 2 and 5): four rows of keys across the grid, with letters or signs, a
 * shift key, backspace and a check key. What the keys type is in core/keys.h. It types nothing itself: it reports keys to
 * its owner, which keeps the text. Only the "ui" task may call these (LVGL is single threaded). */
#ifndef KEYBOARD_H
#define KEYBOARD_H

#include "keys.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

constexpr int KEYBOARD_KEYS = KEYS_PLACES + 7;   /* and shift, backspace, "?123", the two beside space, space, check */

typedef struct {
    bool   symbols;                     /* for stock symbols: capitals only, no shift key, and `.` and `-` beside space */
    void (*on_char)(char c, void *user);
    void (*on_back)(void *user);
    void (*on_go)(void *user);          /* the check key */
    void  *user;
} keyboard_cfg_t;

typedef struct {
    keyboard_cfg_t cfg;
    lv_obj_t      *obj;
    struct {
        uint8_t   kind, place;
        char      ch;
        lv_obj_t *obj, *label, *icon;
    } keys[KEYBOARD_KEYS];
    int          count;
    keys_layer_t layer;
    bool         busy;
} keyboard_t;

/* Builds the keys with their top left corner at (`x`, `y`) of `parent`. `kb` must outlive them. */
void keyboard_build(keyboard_t *kb, lv_obj_t *parent, int x, int y, const keyboard_cfg_t *cfg);

/* Capital or small letters; nothing while the signs show. Tapping the shift key turns it too. */
void keyboard_set_shift(keyboard_t *kb, bool shift);

/* While busy the keys are dimmed and do nothing (a search is running). */
void keyboard_set_busy(keyboard_t *kb, bool busy);

#ifdef __cplusplus
}
#endif
#endif
