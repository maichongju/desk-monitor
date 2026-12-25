/* Sample data (simulator and the board build): canned stock records for the five market states (open, pre-market, after hours, overnight, closed) and for
 * long numbers, missing values, a stock with a short history and a day that ends at 13:00. Lets every state of the Stocks page be checked at any hour;
 * `--stocks-mock n` turns the stocks job off and publishes one for the list in the settings. */
#ifndef STOCKS_PRESETS_H
#define STOCKS_PRESETS_H

#include "hal.h"
#include "stocks/stocks.h"

constexpr int STOCKS_PRESET_COUNT = 9;

const char *stocks_preset_name(int index);

/* Fills `rec` with these stocks; `chosen` is the one with a year of closes, as in the live record. False when `index` is out
 * of range. */
bool stocks_preset_fill(int index, const char *const *symbols, int count, const char *chosen, stocks_rec_t *rec);

/* A canned symbol search: text that starts with SH finds four stocks, SHOP. one, BAD gets a broken answer and the rest finds
 * nothing. As a whole symbol everything but ZZZ exists. */
const hal_http_t *stocks_preset_search(const hal_clock_t *clock);

#endif
