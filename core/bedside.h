/* When the bedside clock covers the screen (docs/v2-guide.md, section 7). Pure C, no LVGL, no platform headers. */
#ifndef BEDSIDE_H
#define BEDSIDE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

constexpr uint32_t BEDSIDE_IDLE_MS = 60'000;   /* it comes (back) when nothing was touched for this long */

/* True while `minute` lies in the hours `from` to `to`, minutes after midnight; the hours may cross midnight. The same
 * time twice is no hours at all, and an unknown time (negative) is never inside. */
[[nodiscard]] bool bedside_hours(int from, int to, int minute);

/* True when the clock is to be shown: inside the hours, and the screen left alone for `idle_ms`. */
[[nodiscard]] bool bedside_due(bool on, int from, int to, int minute, uint32_t idle_ms);

#ifdef __cplusplus
}
#endif
#endif
