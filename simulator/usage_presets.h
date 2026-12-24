/* Simulator only: made-up AI usage for the Home block and the AI usage page. `--usage-mock n` publishes one. */
#ifndef USAGE_PRESETS_H
#define USAGE_PRESETS_H

#include "system/usage.h"

constexpr int USAGE_PRESET_COUNT = 10;
constexpr int USAGE_PRESET_UPDATING = 9;   /* "usual", and the simulator taps Claude's refresh */

const char *usage_preset_name(int index);

/* Fills `rec` for the state `index` at `now` (Unix seconds): 0 usual, 1 nearly full, 2 one service, 3 a limit that has
 * reset, 4 old: the PC has been off, 5 none. False when there is nothing to publish (5, or out of range). */
bool usage_preset_fill(int index, int64_t now, usage_rec_t *rec);

#endif
