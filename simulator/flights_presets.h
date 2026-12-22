/* Simulator only: canned aircraft records. Lets every state of the Flights page be checked without a feed;
 * `--flights-mock n` publishes one and keeps it fresh. */
#ifndef FLIGHTS_PRESETS_H
#define FLIGHTS_PRESETS_H

#include "flights/flights.h"

constexpr int FLIGHTS_PRESET_COUNT = 9;
constexpr int FLIGHTS_PRESET_OLD = 2;    /* the caller publishes this one once, as a cached record */

const char *flights_preset_name(int index);

/* Fills `rec` for the state `index` as it is `now_ms` after the start; false when out of range. 0 eleven planes, 1 none in
 * range, 2 the eleven as old data, 3 ACA028 leaves after 2.5 s and is back after 6 s, 4 little known about the planes and one of them
 * with an emergency code, 5 one plane, 6 as many as the record holds, all moving, 7 planes on top of each other, 8 the longest texts.
 * The radius is that of the settings, so planes outside it are left out. */
bool flights_preset_fill(int index, int radius_nm, uint32_t now_ms, flights_rec_t *rec);

/* How long until the next record of this state. */
uint32_t flights_preset_period_ms(int index);

#endif
