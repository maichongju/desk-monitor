/* Simulator only: canned weather records (mock source) and a list of places for the live source. Lets
 * the control panel exercise every glyph, every "extra" threshold and the missing-value rules without
 * waiting for the real sky to cooperate. */
#ifndef WEATHER_PRESETS_H
#define WEATHER_PRESETS_H

#include "place/place.h"
#include "weather/weather.h"

typedef struct {
    const char *name;
    void (*fill)(weather_rec_t *w);
} weather_preset_t;

int                    weather_preset_count(void);
const weather_preset_t *weather_preset(int index);   /* nullptr when out of range */

int           sim_place_count(void);
const place_t *sim_place(int index);                  /* nullptr when out of range; 0 is PLACE_DEFAULT */

#endif
