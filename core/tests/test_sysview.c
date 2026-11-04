#include <assert.h>
#include <math.h>
#include <string.h>

#include "system/sysview.h"

static void capacity(float pct, float total, const char *want)
{
    char b[40];
    sysview_fmt_capacity(b, sizeof b, pct, total);
    assert(strcmp(b, want) == 0);
}

static void amount(float v, const char *want)
{
    char b[16];
    sysview_fmt_amount(b, sizeof b, v);
    assert(strcmp(b, want) == 0);
}

static void rate(float v, const char *want)
{
    char b[16];
    sysview_fmt_rate(b, sizeof b, v);
    assert(strcmp(b, want) == 0);
}

int main(void)
{
    rate(0, "0.0");
    rate(15, "15.0");
    rate(2.34f, "2.3");
    rate(99.9f, "99.9");
    rate(99.96f, "100");
    rate(112.4f, "112");
    rate(-1, "0.0");

    /* load colours: 50 and 80 are the first of the next colour */
    assert(sysview_load_level(0) == SYS_LEVEL_NORMAL);
    assert(sysview_load_level(49.9f) == SYS_LEVEL_NORMAL);
    assert(sysview_load_level(50) == SYS_LEVEL_WARM);
    assert(sysview_load_level(79.9f) == SYS_LEVEL_WARM);
    assert(sysview_load_level(80) == SYS_LEVEL_HOT);
    assert(sysview_load_level(100) == SYS_LEVEL_HOT);

    /* temperatures: amber from 75, coral from 85 */
    assert(sysview_temp_level(74) == SYS_LEVEL_NORMAL);
    assert(sysview_temp_level(75) == SYS_LEVEL_WARM);
    assert(sysview_temp_level(84) == SYS_LEVEL_WARM);
    assert(sysview_temp_level(85) == SYS_LEVEL_HOT);

    /* drives: amber from 80, coral from 90 */
    assert(sysview_disk_level(79) == SYS_LEVEL_NORMAL);
    assert(sysview_disk_level(80) == SYS_LEVEL_WARM);
    assert(sysview_disk_level(89) == SYS_LEVEL_WARM);
    assert(sysview_disk_level(90) == SYS_LEVEL_HOT);

    /* percent: rounded and kept in range */
    assert(sysview_pct(56.5f) == 57);
    assert(sysview_pct(0.2f) == 0);
    assert(sysview_pct(-3) == 0);
    assert(sysview_pct(140) == 100);
    assert(sysview_pct(NAN) == 0);

    /* amounts: one decimal unless whole or 100 and up */
    amount(14.3f, "14.3");
    amount(32.0f, "32");
    amount(16.0f, "16");
    amount(9.8f, "9.8");
    amount(953.0f, "953");
    amount(120.4f, "120");
    amount(0.0f, "0");

    /* drive capacity: GB under 1024, TB from there, as the mockup */
    capacity(62, 953, "591 of 953 GB");
    capacity(41, 3994, "1.6 of 3.9 TB");   /* 3.9 TB drive */
    capacity(84, 1863, "1.5 of 1.8 TB");
    capacity(100, 512, "512 of 512 GB");
    capacity(0, 256, "0 of 256 GB");
    return 0;
}
