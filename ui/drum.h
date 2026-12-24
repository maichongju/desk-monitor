/* Numbers to turn with a finger, for the time screens of Settings: a caption, the chosen value on a lighter ground and its
 * neighbours above and below. Turning one draws only its own column again. Place them on a block page; `y` is the top of
 * the block they stand on. Only the "ui" task may call these. */
#ifndef DRUM_H
#define DRUM_H

#include <stddef.h>

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/* `options` has a line for each value. An endless drum goes on from the last to the first. Listen for
 * LV_EVENT_VALUE_CHANGED, which only a touch sends; the same holds for drum_half_create(). */
lv_obj_t *drum_create(lv_obj_t *parent, int x, int y, int w, const char *caption, const char *options, bool endless);
void drum_set_options(lv_obj_t *drum, const char *options);   /* of an endless drum */
void drum_set(lv_obj_t *drum, int row);
int  drum_get(const lv_obj_t *drum);

/* Options for a drum of numbers. */
void drum_numbers(char *buf, size_t cap, int first, int last, int step, bool two_digits);

/* The two dots between hours and minutes, with their middle at `x`. */
void drum_dots(lv_obj_t *parent, int x, int y);

/* AM over PM. */
constexpr int DRUM_HALF_W = 84;
lv_obj_t *drum_half_create(lv_obj_t *parent, int x, int y, bool pm);
void drum_half_set(lv_obj_t *half, bool pm);
bool drum_half_pm(const lv_obj_t *half);

#ifdef __cplusplus
}
#endif
#endif
