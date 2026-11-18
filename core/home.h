/* What the Home page decides from its data: which sky the background follows, when it is dark, and which of the
 * optional items have something worth showing (design.md, Home page row). Pure C, no LVGL, no platform headers. */
#ifndef HOME_H
#define HOME_H

#include <stdbool.h>
#include <stddef.h>

#include "printer/printer.h"
#include "records.h"
#include "weather/weather.h"

#ifdef __cplusplus
extern "C" {
#endif

/* An item with fewer degrees of difference, a slower wind or a smaller chance is left out. */
constexpr int HOME_FEELS_MIN_DIFF = 3;   /* displayed degrees */
constexpr int HOME_WIND_MIN_KMH = 25;
constexpr int HOME_AQI_MIN = 51;   /* US AQI: Good stays hidden, Moderate and worse appear */
constexpr int HOME_RAIN_MIN_PCT = 20;

typedef enum : uint8_t { HOME_SKY_CLEAR, HOME_SKY_CLOUDY, HOME_SKY_RAIN, HOME_SKY_SNOW, HOME_SKY_STORM } home_sky_t;

/* The weather the background follows; an unknown code counts as clear. */
home_sky_t home_sky(const weather_rec_t *w);

/* After dark: sunset to sunrise, as the weather data says (is_day). Unknown counts as day. */
bool home_is_dark(const weather_rec_t *w);

/* Feels-like beside the temperature, only when both are known and differ by HOME_FEELS_MIN_DIFF degrees or more
 * in the unit shown. */
bool home_show_feels(const weather_rec_t *w, bool fahrenheit);

/* One wind chip, only at HOME_WIND_MIN_KMH or more. */
bool home_show_wind(const weather_rec_t *w);

/* One air quality chip, only at HOME_AQI_MIN or more (US AQI Moderate and worse). */
bool home_show_aqi(const weather_rec_t *w);

/* Rain chance under an hour, only at HOME_RAIN_MIN_PCT or more. */
bool home_show_rain(opt_i16_t pct);

/* The sun event of the Simple layout: the sunset by day and the next sunrise after dark. `sunset` tells which. */
opt_i16_t home_sun_event(const weather_rec_t *w, bool *sunset);

/* The PC line. A missing sample drops its item; `linked` is false while the PC link is not fresh, which drops the
 * whole line. */
typedef struct {
    bool cpu, gpu, net;   /* which items have data */
    int  cpu_pct;         /* percent */
    int  gpu_temp;        /* degrees C */
} home_pc_t;

home_pc_t home_pc(const sys_rec_t *sys, bool linked);
[[nodiscard]] bool home_pc_any(const home_pc_t *pc);

/* The slot of the three-column Home (Columns = 3) holds Focus, and Print while there is a print to show: under way
 * (prepare, running or paused) or just finished, and the printer link fresh. `linked` is false while the printer has not
 * been heard from; Print is then dropped with no "offline" text. */
bool home_print_in_slot(const printer_rec_t *p, bool linked);

/* The items in the slot are Print (when present) and then Focus, so Focus is the last. */
int home_slot_count(bool print_in_slot);

/* The index of the item the slot shows by itself: Print when a print is shown and no Focus session is under way
 * (running or paused), otherwise Focus. A swipe overrides this until a print or a Focus session starts or ends. */
int home_slot_auto(bool print_in_slot, bool focus_active);

/* A network rate in MB/s as it fits beside an arrow: "0.4", "2.4", "12", "135". */
void home_fmt_rate(char *buf, size_t n, float mb_per_s);

#ifdef __cplusplus
}
#endif
#endif
