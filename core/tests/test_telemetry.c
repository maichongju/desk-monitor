#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "system/telemetry.h"

int main(void)
{
    telemetry_t s;
    char buf[32];

    /* Fresh init: nothing valid, nothing received -> offline. */
    telemetry_init(&s);
    assert(!s.cpu_usage.valid && !s.cpu_temp.valid && !s.net_rx.valid);
    assert(telemetry_freshness(&s, 0) == TELEMETRY_OFFLINE);
    assert(telemetry_freshness(&s, 100000) == TELEMETRY_OFFLINE);

    /* Freshness boundaries. */
    telemetry_mark_updated(&s, 1000);
    assert(telemetry_freshness(&s, 1000) == TELEMETRY_FRESH);
    assert(telemetry_freshness(&s, 1000 + 4999) == TELEMETRY_FRESH);
    assert(telemetry_freshness(&s, 1000 + 5000) == TELEMETRY_STALE);
    assert(telemetry_freshness(&s, 1000 + 15000) == TELEMETRY_STALE);
    assert(telemetry_freshness(&s, 1000 + 15001) == TELEMETRY_OFFLINE);

    /* Clock wrap-around. */
    telemetry_mark_updated(&s, 0xFFFFFF00u);
    assert(telemetry_freshness(&s, 0x100u) == TELEMETRY_FRESH);
    assert(telemetry_freshness(&s, 0xFFFFFF00u + 6000u) == TELEMETRY_STALE);

    /* Missing is not zero. */
    opt_f32_set(&s.cpu_temp, NAN);
    assert(!s.cpu_temp.valid);
    opt_f32_set(&s.cpu_temp, -1.0f);
    assert(!s.cpu_temp.valid);
    opt_f32_fmt(buf, sizeof buf, s.cpu_temp, 0, "--");
    assert(strcmp(buf, "--") == 0);
    assert(strcmp(buf, "0") != 0);

    /* A genuine zero is valid and shown as 0. */
    opt_f32_set(&s.cpu_usage, 0.0f);
    assert(s.cpu_usage.valid);
    opt_f32_fmt(buf, sizeof buf, s.cpu_usage, 0, "--");
    assert(strcmp(buf, "0") == 0);

    opt_f32_set(&s.cpu_usage, 12.34f);
    opt_f32_fmt(buf, sizeof buf, s.cpu_usage, 1, "--");
    assert(strcmp(buf, "12.3") == 0);

    /* Clearing makes it invalid again. */
    opt_f32_clear(&s.cpu_usage);
    assert(!s.cpu_usage.valid);

    /* RAM percent needs both values and total > 0. */
    opt_f32_t p = telemetry_ram_percent(&s);
    assert(!p.valid);
    opt_f32_set(&s.ram_used, 8.0f);
    assert(!telemetry_ram_percent(&s).valid);
    opt_f32_set(&s.ram_total, 32.0f);
    p = telemetry_ram_percent(&s);
    assert(p.valid && fabsf(p.v - 25.0f) < 0.001f);
    opt_f32_set(&s.ram_total, 0.0f);
    assert(!telemetry_ram_percent(&s).valid);

    printf("test_telemetry: all passed\n");
    return 0;
}
