/* What the System page decides and prints from the PC sample: which colour a value gets, and how an amount or a
 * drive capacity reads (docs/mockups/system.html). Pure C, no LVGL, no platform headers. */
#ifndef SYSVIEW_H
#define SYSVIEW_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* One meaning each: normal is teal on a load, ring or bar and plain on a temperature; warm is amber; hot is coral. */
typedef enum : unsigned char { SYS_LEVEL_NORMAL, SYS_LEVEL_WARM, SYS_LEVEL_HOT } sys_level_t;

/* Load, memory and bar fill: under 50 percent normal, 50 to 79 warm, 80 and up hot. */
sys_level_t sysview_load_level(float pct);

/* Temperature in degrees C (whatever unit is shown, the rule is in C): plain under 75, warm to 84, hot from 85. */
sys_level_t sysview_temp_level(float celsius);

/* Drive fullness: normal under 80 percent, warm to 89, hot from 90. */
sys_level_t sysview_disk_level(float pct);

/* A value rounded to a whole percent and kept within 0..100. */
int sysview_pct(float v);

/* An amount in GB or W as it fits a line: "14.3", "32", "953". One decimal unless it is whole or 100 or more. */
void sysview_fmt_amount(char *buf, size_t n, float v);

/* A network rate in MB/s that keeps its width steady: "0.0", "15.0", "99.9", "112". Always one decimal under 100. */
void sysview_fmt_rate(char *buf, size_t n, float mb_s);

/* "590 of 953 GB", or "1.6 of 3.9 TB" from 1024 GB up (GB is 2^30 bytes, as the protocol says). */
void sysview_fmt_capacity(char *buf, size_t n, float used_pct, float total_gb);

#ifdef __cplusplus
}
#endif
#endif
