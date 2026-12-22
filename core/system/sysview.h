/* What the System page shows of the PC sample: which of its looks it is in, which form the disks take, and how each
 * value reads (docs/v2-guide.md, section 7). A missing value is "--" or an empty line, never 0. Pure C, no LVGL, no
 * platform headers. */
#ifndef SYSVIEW_H
#define SYSVIEW_H

#include <stddef.h>
#include <stdint.h>

#include "base/rec.h"
#include "system/telemetry.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum : uint8_t {
    SYS_VIEW_LOADING,   /* just started, nothing heard yet: grey shapes */
    SYS_VIEW_LIVE,
    SYS_VIEW_OLD,       /* dimmed, with its age */
    SYS_VIEW_GONE       /* the PC is off or not connected: one message */
} sys_view_state_t;

/* `heard` is false until a sample arrived; `freshness` is then not read. `waited_ms` is how long the page has been
 * waiting since it started: after TELEMETRY_OFFLINE_AFTER_MS with nothing, the PC is not connected. */
sys_view_state_t sysview_state(bool heard, rec_freshness_t freshness, uint32_t waited_ms);

/* Whether the PC has a graphics card to show: the same rule as on Home. */
bool sysview_has_gpu(const telemetry_t *s);

typedef enum : uint8_t {
    SYS_DISKS_NONE,     /* no drive was sent */
    SYS_DISKS_BARS,     /* one or two: a row and a bar each */
    SYS_DISKS_ROWS,     /* three or four: a row each */
    SYS_DISKS_GRID      /* five or more: two columns */
} sys_disks_form_t;

sys_disks_form_t sysview_disks_form(size_t count);

/* A value rounded to a whole percent and kept within 0..100. */
int sysview_pct(float v);

/* From this percent on, a drive is shown in the warning colour. Judged on the number that is shown. */
constexpr int SYS_DISK_FULL_PCT = 90;
bool sysview_disk_full(float used_pct);

/* "71", without the sign; "--" when missing. */
void sysview_fmt_percent(char *buf, size_t n, opt_f32_t pct);

/* An amount in GB or W as it fits a line: "14.3", "32", "953". One decimal unless it is whole or 100 or more. */
void sysview_fmt_amount(char *buf, size_t n, float v);

/* A network rate in MB/s that keeps its width steady: "0.0", "15.0", "99.9", "112". "--" when missing. */
void sysview_fmt_rate(char *buf, size_t n, opt_f32_t mb_s);

/* "Ping 12 ms", or "No ping". */
void sysview_fmt_ping(char *buf, size_t n, opt_f32_t ms);

/* The lines under the big numbers; "" when there is nothing to say. */
void sysview_cpu_line(char *buf, size_t n, opt_f32_t ghz, opt_f32_t watts);   /* "4.5 GHz, 93 W", or either alone */
void sysview_vram_line(char *buf, size_t n, opt_f32_t used_gb, opt_f32_t total_gb);   /* "11.1 of 16 GB" */
void sysview_free_line(char *buf, size_t n, opt_f32_t used_gb, opt_f32_t total_gb);   /* "16.9 GB free" */

/* The memory of the PC, beside the name: "32 GB"; "" when missing. */
void sysview_memory_size(char *buf, size_t n, opt_f32_t total_gb);

#ifdef __cplusplus
}
#endif
#endif
