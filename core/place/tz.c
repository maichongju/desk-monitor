#include "place/tz.h"

#include <string.h>

#include "place/tz_table.h"

#define DAY_S 86400

const char *tz_rule(const char *name)
{
    size_t lo = 0, hi = TZ_ZONE_COUNT;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        int c = strcmp(name, TZ_ZONES[mid].name);
        if (c == 0) {
            return TZ_RULES[TZ_ZONES[mid].rule];
        }
        if (c < 0) {
            hi = mid;
        } else {
            lo = mid + 1;
        }
    }
    return nullptr;
}

/* ---- the calendar (days since 1970-01-01, proleptic Gregorian) ---- */

static int64_t floor_div(int64_t a, int64_t b)
{
    return a / b - (a % b < 0);
}

static int64_t days_from_civil(int64_t y, int m, int d)
{
    y -= m <= 2;
    int64_t era = floor_div(y, 400);
    unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (153u * (unsigned)(m > 2 ? m - 3 : m + 9) + 2) / 5 + (unsigned)d - 1;
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int64_t)doe - 719468;
}

void tz_split(int64_t seconds, tz_time_t *out)
{
    int64_t days = floor_div(seconds, DAY_S);
    int32_t rest = (int32_t)(seconds - days * DAY_S);
    int64_t z = days + 719468;
    int64_t era = floor_div(z, 146097);
    unsigned doe = (unsigned)(z - era * 146097);
    unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    unsigned mp = (5 * doy + 2) / 153;
    int month = mp < 10 ? (int)mp + 3 : (int)mp - 9;
    *out = (tz_time_t){
        .year = (int16_t)((int64_t)yoe + era * 400 + (month <= 2)),
        .month = (int8_t)month,
        .day = (int8_t)(doy - (153 * mp + 2) / 5 + 1),
        .hour = (int8_t)(rest / 3600),
        .minute = (int8_t)(rest / 60 % 60),
        .second = (int8_t)(rest % 60),
        .weekday = (int8_t)(days + 4 - floor_div(days + 4, 7) * 7),   /* 1970-01-01 was a Thursday */
    };
}

/* ---- the rule: std offset [dst [offset] [,start[/time],end[/time]]] ---- */

typedef struct {
    char    kind;     /* 'M' month.week.weekday, 'J' day of a year without 29 February, 'n' day counted from 0 */
    int     month, week, day;
    int32_t at;       /* seconds after midnight, local; may be negative or past a day */
} change_t;

typedef struct {
    int32_t  std, dst;   /* seconds east of UTC */
    bool     has_dst;
    change_t start, end;
} rule_t;

static bool name_part(const char **p)
{
    const char *s = *p;
    if (*s == '<') {
        const char *close = strchr(s, '>');
        if (close == nullptr) {
            return false;
        }
        *p = close + 1;
        return true;
    }
    while ((*s >= 'A' && *s <= 'Z') || (*s >= 'a' && *s <= 'z')) {
        s++;
    }
    bool ok = s - *p >= 3;
    *p = s;
    return ok;
}

static bool number(const char **p, int *out, int max)
{
    const char *s = *p;
    int v = 0;
    while (*s >= '0' && *s <= '9' && v <= max) {
        v = v * 10 + (*s++ - '0');
    }
    if (s == *p || v > max) {
        return false;
    }
    *p = s;
    *out = v;
    return true;
}

/* [+|-]hh[:mm[:ss]] as seconds. */
static bool duration(const char **p, int32_t *out, int max_hours)
{
    int sign = 1, h, m = 0, s = 0;
    if (**p == '+' || **p == '-') {
        sign = *(*p)++ == '-' ? -1 : 1;
    }
    if (!number(p, &h, max_hours)) {
        return false;
    }
    if (**p == ':') {
        (*p)++;
        if (!number(p, &m, 59)) {
            return false;
        }
        if (**p == ':') {
            (*p)++;
            if (!number(p, &s, 59)) {
                return false;
            }
        }
    }
    *out = sign * (h * 3600 + m * 60 + s);
    return true;
}

static bool change(const char **p, change_t *c)
{
    *c = (change_t){.at = 2 * 3600};
    if (**p == 'M') {
        (*p)++;
        c->kind = 'M';
        if (!number(p, &c->month, 12) || c->month < 1 || *(*p)++ != '.' || !number(p, &c->week, 5) || c->week < 1 ||
            *(*p)++ != '.' || !number(p, &c->day, 6)) {
            return false;
        }
    } else if (**p == 'J') {
        (*p)++;
        c->kind = 'J';
        if (!number(p, &c->day, 365) || c->day < 1) {
            return false;
        }
    } else {
        c->kind = 'n';
        if (!number(p, &c->day, 365)) {
            return false;
        }
    }
    if (**p == '/') {
        (*p)++;
        return duration(p, &c->at, 167);
    }
    return true;
}

static bool parse(const char *p, rule_t *r)
{
    *r = (rule_t){};
    int32_t west;
    if (p == nullptr || !name_part(&p) || !duration(&p, &west, 24)) {
        return false;
    }
    r->std = -west;   /* POSIX counts west of Greenwich as positive */
    if (*p == '\0') {
        return true;
    }
    if (!name_part(&p)) {
        return false;
    }
    r->has_dst = true;
    r->dst = r->std + 3600;
    if (*p != ',' && *p != '\0') {
        if (!duration(&p, &west, 24)) {
            return false;
        }
        r->dst = -west;
    }
    return *p++ == ',' && change(&p, &r->start) && *p++ == ',' && change(&p, &r->end) && *p == '\0';
}

/* The day (since 1970) on which `c` happens in `year`. */
static int64_t change_day(const change_t *c, int year)
{
    int64_t jan1 = days_from_civil(year, 1, 1);
    if (c->kind == 'n') {
        return jan1 + c->day;
    }
    if (c->kind == 'J') {
        bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
        return jan1 + c->day - 1 + (leap && c->day >= 60);
    }
    int64_t first = days_from_civil(year, c->month, 1);
    int64_t next = c->month == 12 ? days_from_civil(year + 1, 1, 1) : days_from_civil(year, c->month + 1, 1);
    int first_weekday = (int)(first + 4 - floor_div(first + 4, 7) * 7);
    int64_t day = first + (c->day - first_weekday + 7) % 7 + (c->week - 1) * 7;
    while (day >= next) {   /* week 5 means the last one */
        day -= 7;
    }
    return day;
}

bool tz_offset(const char *rule, int64_t utc, int32_t *offset)
{
    rule_t r;
    if (!parse(rule, &r)) {
        return false;
    }
    if (!r.has_dst) {
        *offset = r.std;
        return true;
    }
    /* The latest change at or before `utc` says which offset holds: this covers both hemispheres, times past midnight and
     * changes next to new year. A start is given in standard time, an end in daylight time. At one instant (summer time
     * all year) the start wins. */
    tz_time_t now;
    tz_split(utc + r.std, &now);
    int64_t latest = INT64_MIN;
    bool dst = false;
    for (int year = now.year - 1; year <= now.year + 1; year++) {
        int64_t end = change_day(&r.end, year) * DAY_S + r.end.at - r.dst;
        int64_t start = change_day(&r.start, year) * DAY_S + r.start.at - r.std;
        if (end <= utc && end > latest) {
            latest = end;
            dst = false;
        }
        if (start <= utc && start >= latest) {
            latest = start;
            dst = true;
        }
    }
    *offset = dst ? r.dst : r.std;
    return true;
}

bool tz_local(const char *name, int64_t utc, tz_time_t *out)
{
    int32_t offset;
    if (name == nullptr || !tz_offset(tz_rule(name), utc, &offset)) {
        return false;
    }
    tz_split(utc + offset, out);
    return true;
}
