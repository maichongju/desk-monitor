#include "system/sysview.h"

#include <math.h>
#include <stdio.h>

sys_level_t sysview_load_level(float pct)
{
    return pct < 50.0f ? SYS_LEVEL_NORMAL : (pct < 80.0f ? SYS_LEVEL_WARM : SYS_LEVEL_HOT);
}

sys_level_t sysview_temp_level(float celsius)
{
    return celsius < 75.0f ? SYS_LEVEL_NORMAL : (celsius < 85.0f ? SYS_LEVEL_WARM : SYS_LEVEL_HOT);
}

sys_level_t sysview_disk_level(float pct)
{
    return pct < 80.0f ? SYS_LEVEL_NORMAL : (pct < 90.0f ? SYS_LEVEL_WARM : SYS_LEVEL_HOT);
}

int sysview_pct(float v)
{
    if (!(v > 0.0f)) {   /* also catches NaN */
        return 0;
    }
    return v >= 100.0f ? 100 : (int)lroundf(v);
}

void sysview_fmt_amount(char *buf, size_t n, float v)
{
    if (v >= 99.5f || fabsf(v - roundf(v)) < 0.05f) {
        snprintf(buf, n, "%.0f", (double)v);
    } else {
        snprintf(buf, n, "%.1f", (double)v);
    }
}

void sysview_fmt_rate(char *buf, size_t n, float mb_s)
{
    if (!(mb_s > 0.0f)) {   /* also catches NaN */
        snprintf(buf, n, "0.0");
    } else if (mb_s >= 99.95f) {
        snprintf(buf, n, "%.0f", (double)mb_s);
    } else {
        snprintf(buf, n, "%.1f", (double)mb_s);
    }
}

void sysview_fmt_capacity(char *buf, size_t n, float used_pct, float total_gb)
{
    float used_gb = total_gb * used_pct / 100.0f;
    char u[16], t[16];
    if (total_gb >= 1024.0f) {
        sysview_fmt_amount(u, sizeof u, used_gb / 1024.0f);
        sysview_fmt_amount(t, sizeof t, total_gb / 1024.0f);
        snprintf(buf, n, "%s of %s TB", u, t);
    } else {
        sysview_fmt_amount(u, sizeof u, used_gb);
        sysview_fmt_amount(t, sizeof t, total_gb);
        snprintf(buf, n, "%s of %s GB", u, t);
    }
}
