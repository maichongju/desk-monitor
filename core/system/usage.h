/* How much of the Claude and ChatGPT (Codex) limits is used, as the PC agent reports it (protocol/README.md, "AI usage"),
 * and the rules that say what is shown: which window Home has, amber, passed resets, age and the estimate of the week.
 * Pure C, no LVGL, no platform headers. */
#ifndef USAGE_H
#define USAGE_H

#include <stddef.h>
#include <stdint.h>

#include "records.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum : uint8_t { USAGE_CLAUDE, USAGE_CODEX, USAGE_SERVICES } usage_id_t;

constexpr int     USAGE_WARN_PCT = 80;                      /* amber from here */
constexpr int64_t USAGE_WEEK_S = 7 * 24 * 60 * 60;          /* a week began this long before its reset */
constexpr int64_t USAGE_ESTIMATE_AFTER_S = 24 * 60 * 60;    /* no estimate before so much of the week has passed */
constexpr int64_t USAGE_OLD_AFTER_S = 15 * 60;              /* three readings missed */
constexpr int64_t USAGE_STATUS_OLD_AFTER_S = 20 * 60;       /* a status not heard again for so long says nothing */

/* What the service's status page says about the parts that are used. */
typedef enum : uint8_t { USAGE_STATUS_UNKNOWN, USAGE_STATUS_OK, USAGE_STATUS_PROBLEM, USAGE_STATUS_DOWN } usage_status_t;

typedef struct {
    bool    have;
    uint8_t pct;         /* 0..100 */
    int64_t resets_at;   /* Unix seconds, 0 = not known */
} usage_window_t;

typedef struct {
    bool           have;       /* there is at least one window */
    int64_t        read_at;    /* when the PC read it, Unix seconds */
    usage_window_t session;    /* the 5-hour limit */
    usage_window_t week;
} usage_service_t;

/* STORE_USAGE. All times are by the PC's clock; `sent_at` is what it read when the message left, so "now" is that plus
 * the age of the record, whatever the device's own clock says. */
typedef struct {
    int64_t         sent_at;
    usage_service_t service[USAGE_SERVICES];
    usage_status_t  status[USAGE_SERVICES];    /* as last sent; read it with usage_status() */
    bool            linked;                    /* the PC agent is linked, so a refresh can be asked for */
    uint8_t         answers[USAGE_SERVICES];   /* counts the messages that answered a refresh of the service */
} usage_rec_t;

/* "Claude", "ChatGPT". */
const char *usage_name(usage_id_t id);

/* How many services have numbers. */
[[nodiscard]] int usage_count(const usage_rec_t *u);

/* The PC's time `age_ms` after the message came. */
[[nodiscard]] int64_t usage_now(const usage_rec_t *u, uint32_t age_ms);

/* Seconds since the oldest shown reading. */
[[nodiscard]] int64_t usage_age_s(const usage_rec_t *u, uint32_t age_ms);

/* The status of a service `age_ms` after the message came: unknown with the PC gone or once it is old. */
[[nodiscard]] usage_status_t usage_status(const usage_rec_t *u, usage_id_t id, uint32_t age_ms);

/* The service is known to have a problem or to be down. */
[[nodiscard]] bool usage_status_bad(usage_status_t s);

/* "just now", "3 min ago", "2h 45m ago": how long ago a service's numbers were read. */
void usage_age_words(char *buf, size_t n, const usage_service_t *s, int64_t now);

/* The window's reset time has come, so nobody knows its number. */
[[nodiscard]] bool usage_passed(const usage_window_t *w, int64_t now);

/* The percentage, or -1 when there is none (no window, or it has reset). */
[[nodiscard]] int usage_pct(const usage_window_t *w, int64_t now);

/* Whether Home shows the week for this service instead of the 5 hours: the week is at USAGE_WARN_PCT or more and higher,
 * or there is no 5-hour window. */
[[nodiscard]] bool usage_shows_week(const usage_service_t *s, int64_t now);

typedef enum : uint8_t {
    USAGE_ESTIMATE_NONE,
    USAGE_ESTIMATE_RUNS_OUT,   /* at the average rate since the week began it is used up before the reset, at `*when` */
    USAGE_ESTIMATE_USED_UP
} usage_estimate_t;

usage_estimate_t usage_estimate(const usage_service_t *s, int64_t now, int64_t *when);

/* The wall clock at `utc`: by the place's time zone, else shifted by `offset_s` (usage_offset()). */
void usage_local(const char *zone, int offset_s, int64_t utc, time_rec_t *out);

/* How far the clock on the screen is from UTC, from what it shows now; to the nearest quarter of an hour. */
[[nodiscard]] int usage_offset(const time_rec_t *shown, int64_t now);

/* ---- words ---- */

/* "Resets 17:40" on Home; for the week "Resets Sun". "Has reset", or "" without a time. */
void usage_home_reset(char *buf, size_t n, const usage_window_t *w, bool week, int64_t now, const char *zone, int offset_s,
                      bool use24);

/* "Resets 17:40, in 4h 20m", "Resets Sunday 09:00", "Has reset" or "". */
void usage_page_reset(char *buf, size_t n, const usage_window_t *w, bool week, int64_t now, const char *zone, int offset_s,
                      bool use24);

/* The amber line of the page, "" when there is none. */
void usage_estimate_text(char *buf, size_t n, const usage_service_t *s, int64_t now, const char *zone, int offset_s);

/* "Updated 2h 45m ago" for readings older than USAGE_OLD_AFTER_S, else "". */
void usage_old_note(char *buf, size_t n, int64_t age_s);

#ifdef __cplusplus
}
#endif
#endif
