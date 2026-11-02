/* Bodies of the records kept in the store. One struct per store id; a provider fills a private copy
 * and publishes it with store_publish(). Grows with the milestones (weather, stocks, device). */
#ifndef RECORDS_H
#define RECORDS_H

#include "telemetry.h"

#ifdef __cplusplus
extern "C" {
#endif

/* STORE_TIME: local time of day, already adjusted for the time zone. */
typedef struct {
    int8_t hour;     /* 0..23 */
    int8_t minute;   /* 0..59 */
} time_rec_t;

/* STORE_SYS: the PC telemetry sample (telemetry_t). */
typedef telemetry_t sys_rec_t;

#ifdef __cplusplus
}
#endif
#endif
