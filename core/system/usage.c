#include "system/usage.h"

#include <stdio.h>
#include <string.h>

#include "clockfmt.h"
#include "time_mark.h"

const char *usage_name(usage_id_t id)
{
    return id == USAGE_CLAUDE ? "Claude" : "ChatGPT";
}

int usage_count(const usage_rec_t *u)
{
    int n = 0;
    for (int i = 0; i < USAGE_SERVICES; i++) {
        n += u->service[i].have ? 1 : 0;
    }
    return n;
}

int64_t usage_now(const usage_rec_t *u, uint32_t age_ms)
{
    return u->sent_at + age_ms / 1000;
}

int64_t usage_age_s(const usage_rec_t *u, uint32_t age_ms)
{
    int64_t now = usage_now(u, age_ms), oldest = now;
    for (int i = 0; i < USAGE_SERVICES; i++) {
        if (u->service[i].have && u->service[i].read_at < oldest) {
            oldest = u->service[i].read_at;
        }
    }
    return now - oldest;
}

usage_status_t usage_status(const usage_rec_t *u, usage_id_t id, uint32_t age_ms)
{
    return u->linked && age_ms / 1000 <= USAGE_STATUS_OLD_AFTER_S ? u->status[id] : USAGE_STATUS_UNKNOWN;
}

bool usage_status_bad(usage_status_t s)
{
    return s == USAGE_STATUS_PROBLEM || s == USAGE_STATUS_DOWN;
}

bool usage_passed(const usage_window_t *w, int64_t now)
{
    return w->have && w->resets_at > 0 && now >= w->resets_at;
}

int usage_pct(const usage_window_t *w, int64_t now)
{
    return w->have && !usage_passed(w, now) ? w->pct : -1;
}

bool usage_shows_week(const usage_service_t *s, int64_t now)
{
    if (!s->week.have || !s->session.have) {
        return s->week.have;
    }
    int week = usage_pct(&s->week, now);
    return week >= USAGE_WARN_PCT && week > usage_pct(&s->session, now);
}

usage_estimate_t usage_estimate(const usage_service_t *s, int64_t now, int64_t *when)
{
    const usage_window_t *w = &s->week;
    if (usage_pct(w, now) < 0) {
        return USAGE_ESTIMATE_NONE;
    }
    if (w->pct >= 100) {
        return USAGE_ESTIMATE_USED_UP;
    }
    if (w->resets_at <= 0 || w->pct == 0) {
        return USAGE_ESTIMATE_NONE;
    }
    /* The rate is that of the moment the number was read, not of now. */
    int64_t start = w->resets_at - USAGE_WEEK_S, gone = s->read_at - start;
    if (gone < USAGE_ESTIMATE_AFTER_S) {
        return USAGE_ESTIMATE_NONE;
    }
    int64_t full = start + gone * 100 / w->pct;
    if (full >= w->resets_at || full <= now) {
        return USAGE_ESTIMATE_NONE;
    }
    *when = full;
    return USAGE_ESTIMATE_RUNS_OUT;
}

void usage_local(const char *zone, int offset_s, int64_t utc, time_rec_t *out)
{
    if (zone != nullptr && time_rec_in_zone(zone, utc, out)) {
        return;
    }
    int64_t s = utc + offset_s;
    *out = (time_rec_t){.hour = (int8_t)(s / 3600 % 24), .minute = (int8_t)(s / 60 % 60),
                        .weekday = (int8_t)((s / 86400 + 4) % 7)};   /* 1 January 1970 was a Thursday */
}

int usage_offset(const time_rec_t *shown, int64_t now)
{
    if (shown->hour < 0) {
        return 0;
    }
    constexpr int DAY = 24 * 60;
    int diff = (shown->hour * 60 + shown->minute - (int)(now / 60 % DAY) + DAY) % DAY;
    if (diff > 14 * 60) {
        diff -= DAY;   /* zones reach from UTC-12 to UTC+14 */
    }
    int quarters = (diff >= 0 ? diff + 7 : diff - 7) / 15;
    return quarters * 15 * 60;
}

/* ---- words ---- */

static void clock_of(char *buf, size_t n, const time_rec_t *t, bool use24)
{
    char time[16], half[4];
    clockfmt_time(time, sizeof time, half, sizeof half, t->hour, t->minute, use24);
    snprintf(buf, n, "%s%s%s", time, half[0] != '\0' ? " " : "", half);
}

/* "35m", "4h 20m", "2 days": how long, rounded up to the minute. */
static void span(char *buf, size_t n, int64_t seconds)
{
    long long minutes = (seconds + 59) / 60;
    if (minutes < 1) {
        minutes = 1;
    }
    if (minutes < 60) {
        snprintf(buf, n, "%lldm", minutes);
    } else if (minutes < 24 * 60) {
        snprintf(buf, n, "%lldh %lldm", minutes / 60, minutes % 60);
    } else {
        long long days = minutes / (24 * 60);
        snprintf(buf, n, "%lld day%s", days, days == 1 ? "" : "s");
    }
}

/* What both reset texts say when there is no time to tell. */
static bool no_time(char *buf, size_t n, const usage_window_t *w, int64_t now)
{
    if (usage_passed(w, now)) {
        snprintf(buf, n, "Has reset");
        return true;
    }
    if (!w->have || w->resets_at <= 0) {
        snprintf(buf, n, "%s", "");
        return true;
    }
    return false;
}

void usage_home_reset(char *buf, size_t n, const usage_window_t *w, bool week, int64_t now, const char *zone, int offset_s,
                      bool use24)
{
    if (no_time(buf, n, w, now)) {
        return;
    }
    time_rec_t t;
    usage_local(zone, offset_s, w->resets_at, &t);
    char at[24];
    if (week) {
        snprintf(at, sizeof at, "%.3s", clockfmt_weekday(t.weekday));
    } else {
        clock_of(at, sizeof at, &t, use24);
    }
    snprintf(buf, n, "Resets %s", at);
}

void usage_page_reset(char *buf, size_t n, const usage_window_t *w, bool week, int64_t now, const char *zone, int offset_s,
                      bool use24)
{
    if (no_time(buf, n, w, now)) {
        return;
    }
    time_rec_t t;
    usage_local(zone, offset_s, w->resets_at, &t);
    char at[24], in[24];
    clock_of(at, sizeof at, &t, use24);
    if (week) {
        snprintf(buf, n, "Resets %s %s", clockfmt_weekday(t.weekday), at);
    } else {
        span(in, sizeof in, w->resets_at - now);
        snprintf(buf, n, "Resets %s, in %s", at, in);
    }
}

void usage_estimate_text(char *buf, size_t n, const usage_service_t *s, int64_t now, const char *zone, int offset_s)
{
    int64_t when = 0;
    time_rec_t t;
    switch (usage_estimate(s, now, &when)) {
    case USAGE_ESTIMATE_RUNS_OUT:
        usage_local(zone, offset_s, when, &t);
        snprintf(buf, n, "At this rate the week is used up on %s", clockfmt_weekday(t.weekday));
        return;
    case USAGE_ESTIMATE_USED_UP:
        snprintf(buf, n, "The week is used up");
        return;
    case USAGE_ESTIMATE_NONE:
        break;
    }
    snprintf(buf, n, "%s", "");
}

void usage_age_words(char *buf, size_t n, const usage_service_t *s, int64_t now)
{
    int64_t age = now - s->read_at;
    char    ago[24];
    if (age < 60) {
        snprintf(buf, n, "just now");
        return;
    }
    if (age < 60 * 60) {
        snprintf(ago, sizeof ago, "%lld min", (long long)(age / 60));
    } else {
        span(ago, sizeof ago, age - age % 60);
    }
    snprintf(buf, n, "%s ago", ago);
}

void usage_old_note(char *buf, size_t n, int64_t age_s)
{
    if (age_s <= USAGE_OLD_AFTER_S) {
        snprintf(buf, n, "%s", "");
        return;
    }
    char ago[24];
    if (age_s < 60 * 60) {
        snprintf(ago, sizeof ago, "%lld min", (long long)(age_s / 60));
    } else {
        span(ago, sizeof ago, age_s - age_s % 60);
    }
    snprintf(buf, n, "Updated %s ago", ago);
}
