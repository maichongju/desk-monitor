/* Simulator only: canned aircraft records, the sample data of docs/mockups/flights.html. Lets every state of the
 * Flights page be checked without a feed; `--flights-mock n` publishes one and keeps it fresh. */
#ifndef FLIGHTS_PRESETS_H
#define FLIGHTS_PRESETS_H

#include "flights/flights.h"

constexpr int FLIGHTS_PRESET_COUNT = 5;

const char *flights_preset_name(int index);

/* Fills `rec` for the state `index`: 0 eleven planes, 1 none in range, 2 the same eleven (the caller publishes
 * it as a cached, stale record), 3 the same eleven, then `flights_preset_drop` takes ACA854 out, 4 the same eleven with
 * BAW5CA squawking 7700. False when out of range. */
bool flights_preset_fill(int index, flights_rec_t *rec);

/* Removes the plane `callsign` from `rec`; used by preset 3 to make a selected plane leave range. */
void flights_preset_drop(flights_rec_t *rec, const char *callsign);

#endif
