/* The generated table of time zones (tz_table.c, tools/gen_tz_table.py). Only tz.c reads it. */
#ifndef TZ_TABLE_H
#define TZ_TABLE_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    const char *name;   /* IANA name, "America/Toronto" */
    uint8_t     rule;   /* index into TZ_RULES */
} tz_zone_t;

extern const char *const TZ_RULES[];
extern const tz_zone_t   TZ_ZONES[];   /* sorted by name, for a binary search */
extern const size_t      TZ_ZONE_COUNT;

#endif
