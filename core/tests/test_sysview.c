#include <assert.h>
#include <math.h>
#include <string.h>

#include "system/sysview.h"

static constexpr opt_f32_t NONE = {};
#define HAS(x) ((opt_f32_t){.valid = true, .v = (x)})

static void is(const char *got, const char *want)
{
    assert(strcmp(got, want) == 0);
}

static void test_the_state(void)
{
    assert(sysview_state(false, REC_OFFLINE, 0) == SYS_VIEW_LOADING);
    assert(sysview_state(false, REC_OFFLINE, TELEMETRY_OFFLINE_AFTER_MS - 1) == SYS_VIEW_LOADING);
    assert(sysview_state(false, REC_OFFLINE, TELEMETRY_OFFLINE_AFTER_MS) == SYS_VIEW_GONE);
    assert(sysview_state(true, REC_FRESH, 0) == SYS_VIEW_LIVE);
    assert(sysview_state(true, REC_STALE, 0) == SYS_VIEW_OLD);
    assert(sysview_state(true, REC_OFFLINE, 0) == SYS_VIEW_GONE);
}

static void test_the_parts(void)
{
    telemetry_t s;
    telemetry_init(&s);
    assert(!sysview_has_gpu(&s));
    s.gpu_temp = HAS(60);
    assert(sysview_has_gpu(&s));
    s.gpu_temp = NONE;
    s.gpu_usage = HAS(0);
    assert(sysview_has_gpu(&s));

    assert(sysview_disks_form(0) == SYS_DISKS_NONE);
    assert(sysview_disks_form(1) == SYS_DISKS_BARS);
    assert(sysview_disks_form(2) == SYS_DISKS_BARS);
    assert(sysview_disks_form(3) == SYS_DISKS_ROWS);
    assert(sysview_disks_form(4) == SYS_DISKS_ROWS);
    assert(sysview_disks_form(5) == SYS_DISKS_GRID);
    assert(sysview_disks_form(TELEMETRY_DISKS_MAX) == SYS_DISKS_GRID);

    assert(!sysview_disk_full(89.4f));
    assert(sysview_disk_full(89.5f));   /* it reads 90 */
    assert(sysview_disk_full(100));
}

static void test_the_numbers(void)
{
    assert(sysview_pct(56.5f) == 57);
    assert(sysview_pct(0.2f) == 0);
    assert(sysview_pct(-3) == 0);
    assert(sysview_pct(140) == 100);
    assert(sysview_pct(NAN) == 0);

    char b[32];
    sysview_fmt_percent(b, sizeof b, NONE);
    is(b, "--");
    sysview_fmt_percent(b, sizeof b, HAS(99.6f));
    is(b, "100");

    static const struct { float v; const char *want; } AMOUNTS[] = {
        {14.3f, "14.3"}, {32, "32"}, {9.8f, "9.8"}, {953, "953"}, {120.4f, "120"}, {0, "0"}};
    for (size_t i = 0; i < sizeof AMOUNTS / sizeof AMOUNTS[0]; i++) {
        sysview_fmt_amount(b, sizeof b, AMOUNTS[i].v);
        is(b, AMOUNTS[i].want);
    }
    static const struct { float v; const char *want; } RATES[] = {
        {0, "0.0"}, {15, "15.0"}, {2.34f, "2.3"}, {99.9f, "99.9"}, {99.96f, "100"}, {112.4f, "112"}, {-1, "0.0"}};
    for (size_t i = 0; i < sizeof RATES / sizeof RATES[0]; i++) {
        sysview_fmt_rate(b, sizeof b, HAS(RATES[i].v));
        is(b, RATES[i].want);
    }
    sysview_fmt_rate(b, sizeof b, NONE);
    is(b, "--");

    sysview_fmt_ping(b, sizeof b, HAS(12.3f));
    is(b, "Ping 12 ms");
    sysview_fmt_ping(b, sizeof b, NONE);
    is(b, "No ping");
}

static void test_the_lines(void)
{
    char b[32];
    sysview_cpu_line(b, sizeof b, HAS(4.51f), HAS(93.2f));
    is(b, "4.5 GHz, 93 W");
    sysview_cpu_line(b, sizeof b, HAS(4.5f), NONE);
    is(b, "4.5 GHz");
    sysview_cpu_line(b, sizeof b, NONE, HAS(93));
    is(b, "93 W");
    sysview_cpu_line(b, sizeof b, NONE, NONE);
    is(b, "");

    sysview_vram_line(b, sizeof b, HAS(11.1f), HAS(16));
    is(b, "11.1 of 16 GB");
    sysview_vram_line(b, sizeof b, HAS(17), HAS(16));   /* more than there is: nonsense */
    is(b, "");
    sysview_vram_line(b, sizeof b, HAS(4), NONE);
    is(b, "");

    sysview_free_line(b, sizeof b, HAS(15.1f), HAS(32));
    is(b, "16.9 GB free");
    sysview_free_line(b, sizeof b, NONE, HAS(32));
    is(b, "");

    sysview_memory_size(b, sizeof b, HAS(128));
    is(b, "128 GB");
    sysview_memory_size(b, sizeof b, NONE);
    is(b, "");
}

int main(void)
{
    test_the_state();
    test_the_parts();
    test_the_numbers();
    test_the_lines();
    return 0;
}
