#include "system/sysview.h"

#include <math.h>
#include <stdio.h>

sys_view_state_t sysview_state(bool heard, rec_freshness_t freshness, uint32_t waited_ms)
{
    if (!heard) {
        return waited_ms < TELEMETRY_OFFLINE_AFTER_MS ? SYS_VIEW_LOADING : SYS_VIEW_GONE;
    }
    return freshness == REC_OFFLINE ? SYS_VIEW_GONE : freshness == REC_FRESH ? SYS_VIEW_LIVE : SYS_VIEW_OLD;
}

bool sysview_has_gpu(const telemetry_t *s)
{
    return s->gpu_usage.valid || s->gpu_temp.valid;
}

sys_disks_form_t sysview_disks_form(size_t count)
{
    return count == 0 ? SYS_DISKS_NONE : count <= 2 ? SYS_DISKS_BARS : count <= 4 ? SYS_DISKS_ROWS : SYS_DISKS_GRID;
}

int sysview_pct(float v)
{
    if (!(v > 0.0f)) {   /* also catches NaN */
        return 0;
    }
    return v >= 100.0f ? 100 : (int)lroundf(v);
}

bool sysview_disk_full(float used_pct)
{
    return sysview_pct(used_pct) >= SYS_DISK_FULL_PCT;
}

void sysview_fmt_percent(char *buf, size_t n, opt_f32_t pct)
{
    if (pct.valid) {
        snprintf(buf, n, "%d", sysview_pct(pct.v));
    } else {
        snprintf(buf, n, "--");
    }
}

void sysview_fmt_amount(char *buf, size_t n, float v)
{
    if (v >= 99.5f || fabsf(v - roundf(v)) < 0.05f) {
        snprintf(buf, n, "%.0f", (double)v);
    } else {
        snprintf(buf, n, "%.1f", (double)v);
    }
}

void sysview_fmt_rate(char *buf, size_t n, opt_f32_t mb_s)
{
    if (!mb_s.valid) {
        snprintf(buf, n, "--");
    } else if (!(mb_s.v > 0.0f)) {
        snprintf(buf, n, "0.0");
    } else {
        snprintf(buf, n, mb_s.v >= 99.95f ? "%.0f" : "%.1f", (double)mb_s.v);
    }
}

void sysview_fmt_ping(char *buf, size_t n, opt_f32_t ms)
{
    if (ms.valid) {
        snprintf(buf, n, "Ping %.0f ms", (double)ms.v);
    } else {
        snprintf(buf, n, "No ping");
    }
}

void sysview_cpu_line(char *buf, size_t n, opt_f32_t ghz, opt_f32_t watts)
{
    if (ghz.valid && watts.valid) {
        snprintf(buf, n, "%.1f GHz, %.0f W", (double)ghz.v, (double)watts.v);
    } else if (ghz.valid) {
        snprintf(buf, n, "%.1f GHz", (double)ghz.v);
    } else if (watts.valid) {
        snprintf(buf, n, "%.0f W", (double)watts.v);
    } else if (n > 0) {
        buf[0] = '\0';
    }
}

/* Used and total make sense together. */
static bool pair(opt_f32_t used, opt_f32_t total)
{
    return used.valid && total.valid && total.v > 0.0f && used.v <= total.v;
}

void sysview_vram_line(char *buf, size_t n, opt_f32_t used_gb, opt_f32_t total_gb)
{
    if (!pair(used_gb, total_gb)) {
        if (n > 0) {
            buf[0] = '\0';
        }
        return;
    }
    char used[16], total[16];
    sysview_fmt_amount(used, sizeof used, used_gb.v);
    sysview_fmt_amount(total, sizeof total, total_gb.v);
    snprintf(buf, n, "%s of %s GB", used, total);
}

void sysview_free_line(char *buf, size_t n, opt_f32_t used_gb, opt_f32_t total_gb)
{
    if (!pair(used_gb, total_gb)) {
        if (n > 0) {
            buf[0] = '\0';
        }
        return;
    }
    char free_gb[16];
    sysview_fmt_amount(free_gb, sizeof free_gb, total_gb.v - used_gb.v);
    snprintf(buf, n, "%s GB free", free_gb);
}

void sysview_memory_size(char *buf, size_t n, opt_f32_t total_gb)
{
    if (total_gb.valid && total_gb.v > 0.0f) {
        char total[16];
        sysview_fmt_amount(total, sizeof total, total_gb.v);
        snprintf(buf, n, "%s GB", total);
    } else if (n > 0) {
        buf[0] = '\0';
    }
}
