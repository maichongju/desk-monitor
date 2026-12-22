/* The steps and the large number of a screen where something on the PC or phone is confirmed with a code: setting up the
 * printer and pairing a PC. Only the "ui" task may call these. */
#ifndef CODE_STEPS_H
#define CODE_STEPS_H

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

constexpr int CODE_STEPS_WORDS_X = 56;   /* the words of a step, from its left end */
constexpr int CODE_STEPS_WORDS_Y = 28;   /* and their baseline, from its top */

/* A step's number in a circle and its words. */
void code_steps_add(lv_obj_t *parent, int x, int y, const char *number, const char *words);

/* Six digits in two halves. */
void code_steps_code(lv_obj_t *parent, int x, int baseline, const char *code);

#ifdef __cplusplus
}
#endif
#endif
