/* How the words of Home read (docs/v2-guide.md, section 7). Pure C, no LVGL, no platform headers. */
#ifndef HOME_TEXT_H
#define HOME_TEXT_H

#include <stddef.h>

#include "weather/weather.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The one line under the temperature: "Snow until 22:00" ("until 10 PM") while something falls and `until` says when it
 * stops, otherwise the condition. "--" for unknown weather. */
void home_weather_line(char *buf, size_t cap, opt_i16_t code, opt_i16_t is_day, opt_i16_t until, bool use24);

/* When a print that has `remaining` minutes to go is done, from the time now: "Done at 19:11", "Done at 7:11 PM". Empty
 * when either is unknown (negative). A print that ends on another day says so: "Done tomorrow, 07:10", "Done in 2 days".
 * `narrow`: for half a row, where the time left stands right above it: "Done at 07:10", "Done 7:10 AM". */
void home_done_line(char *buf, size_t cap, int now_minute, int remaining, bool use24, bool narrow);

#ifdef __cplusplus
}
#endif
#endif
