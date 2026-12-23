/* Bodies of the records kept in the store. One struct per store id; a provider fills a private copy
 * and publishes it with store_publish(). Grows with the milestones (weather, stocks, device). */
#ifndef RECORDS_H
#define RECORDS_H

#include "system/telemetry.h"

#ifdef __cplusplus
extern "C" {
#endif

/* STORE_TIME: local time and date, already adjusted for the time zone. A provider that does not know the
 * date leaves `day` at 0 and the Home page shows no date line; one that does not know the time sets `hour`
 * to -1 (and `day` to 0). */
typedef struct {
    int8_t hour;      /* 0..23 */
    int8_t minute;    /* 0..59 */
    int8_t weekday;   /* 0 Sunday .. 6 Saturday */
    int8_t month;     /* 1..12 */
    int8_t day;       /* 1..31; 0 = date unknown */
} time_rec_t;

/* Minutes after midnight, or -1 while the time is not known. */
[[nodiscard]] static inline int time_rec_minute(const time_rec_t *t)
{
    return t->hour >= 0 ? t->hour * 60 + t->minute : -1;
}

/* STORE_SYS: the PC telemetry sample (telemetry_t). */
typedef telemetry_t sys_rec_t;

#ifdef __cplusplus
}
#endif
#endif
