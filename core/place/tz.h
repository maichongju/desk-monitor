/* Local time from UTC for a zone by its IANA name. The daylight-saving rule of every zone is built in (tz_table.c, made
 * from the tz database), so the clock changes on the right day without a connection. A rule holds from the table's date
 * on; changes before it are not known. Pure C. */
#ifndef TZ_H
#define TZ_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

constexpr int TZ_NAME_MAX = 40;   /* holds every IANA name and its terminator */

typedef struct {
    int16_t year;
    int8_t  month, day;       /* 1..12, 1..31 */
    int8_t  hour, minute, second;
    int8_t  weekday;          /* 0 Sunday .. 6 Saturday */
} tz_time_t;

/* The zone's POSIX TZ rule ("EST5EDT,M3.2.0,M11.1.0"), or nullptr for a name the table does not have. */
const char *tz_rule(const char *name);

/* Seconds east of UTC at the moment `utc` (seconds since 1970) under a POSIX TZ rule. False for a rule that cannot be
 * read; `*offset` is then not set. */
[[nodiscard]] bool tz_offset(const char *rule, int64_t utc, int32_t *offset);

/* The calendar date and clock of `seconds` since 1970, taken as they are (no zone). */
void tz_split(int64_t seconds, tz_time_t *out);

/* The wall time in zone `name` at `utc`. False when the zone is not known. */
[[nodiscard]] bool tz_local(const char *name, int64_t utc, tz_time_t *out);

#ifdef __cplusplus
}
#endif
#endif
