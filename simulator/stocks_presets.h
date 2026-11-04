/* Simulator only: canned stock records for the five market states (open, pre-market, after hours,
 * overnight, closed), the demo data of docs/mockups/stocks.html. Lets every state of the Stocks page be
 * checked at any hour; `--stocks-mock n` turns the stocks job off and publishes one. */
#ifndef STOCKS_PRESETS_H
#define STOCKS_PRESETS_H

#include "stocks/stocks.h"

constexpr int STOCKS_PRESET_COUNT = 5;

const char *stocks_preset_name(int index);

/* Fills `rec` with eight stocks in the state `index` (0 open, 1 pre-market, 2 after hours, 3 overnight,
 * 4 closed); false when out of range. */
bool stocks_preset_fill(int index, stocks_rec_t *rec);

#endif
