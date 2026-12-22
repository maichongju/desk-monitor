/* Formatting of the time of day for display. Pure C. */
#ifndef CLOCKFMT_H
#define CLOCKFMT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 24 hour: "07:05" (two digits). 12 hour: "7:05" (no leading zero) and `suffix` is "AM" or "PM".
 * `suffix` may be NULL; for 24 hour it receives "". hour 0..23, minute 0..59, otherwise "--:--". */
void clockfmt_time(char *buf, size_t n, char *suffix, size_t suffix_n, int hour, int minute, bool use24);

/* How long ago, for old data: "35 min", "3 h", "2 days"; "" for less than a minute. */
void clockfmt_age(char *buf, size_t n, uint32_t age_ms);

/* English names for the date line: "Sunday" for 0, "November" for 11; "" when out of range. */
const char *clockfmt_weekday(int weekday);
const char *clockfmt_month(int month);

#ifdef __cplusplus
}
#endif
#endif
