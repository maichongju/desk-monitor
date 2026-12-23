/* Sample data for the stages before the board has a network: the simulator's canned records (weather, stocks, planes,
 * printer) published into the store, and its mock PC agent linked through the real protocol code, once a second. */
#ifndef SAMPLE_DATA_H
#define SAMPLE_DATA_H

#include "base/store.h"
#include "hal.h"
#include "settings.h"

/* All three must outlive the program's run. */
void sample_data_start(store_t *store, settings_t *settings, const hal_clock_t *clock);

/* Call often: publishes what is due. */
void sample_data_step(uint32_t now_ms);

/* Everything again, now (Refresh in the menu). */
void sample_data_refresh(void);
/* Another of the weather presets (weather_presets.h). */
void sample_data_weather(int preset);

/* The stock the Stocks page shows. */
void sample_data_choose_stock(const char *symbol);

/* The PC link, for the screen of Settings that pairs a PC. */
const void *sample_data_pc_link(void);

#endif
