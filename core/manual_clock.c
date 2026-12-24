#include "manual_clock.h"

/* Days since 1970-01-01 for a proleptic Gregorian date (Howard Hinnant's algorithm). */
static int64_t days_from_civil(int y, int m, int d)
{
    y -= m <= 2;
    int64_t era = (y >= 0 ? y : y - 399) / 400;
    int     yoe = (int)(y - era * 400);
    int     doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    int     doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

static void civil_from_days(int64_t z, int *y, int *m, int *d)
{
    z += 719468;
    int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    int     doe = (int)(z - era * 146097);
    int     yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int     doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    int     mp = (5 * doy + 2) / 153;
    *d = doy - (153 * mp + 2) / 5 + 1;
    *m = mp + (mp < 10 ? 3 : -9);
    *y = (int)(yoe + era * 400) + (*m <= 2);
}

void manual_clock_init(manual_clock_t *c, const hal_clock_t *clock)
{
    *c = (manual_clock_t){.clock = clock};
}

int manual_clock_days_in_month(int year, int month)
{
    static const int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month < 1 || month > 12) {
        return 0;
    }
    bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    return days[month - 1] + (month == 2 && leap);
}

bool manual_clock_valid(const wall_time_t *t)
{
    return t->year >= MANUAL_CLOCK_YEAR_MIN && t->year <= MANUAL_CLOCK_YEAR_MAX && t->month >= 1 && t->month <= 12 &&
           t->day >= 1 && t->day <= manual_clock_days_in_month(t->year, t->month) && t->hour >= 0 && t->hour <= 23 &&
           t->minute >= 0 && t->minute <= 59 && t->second >= 0 && t->second <= 59;
}

bool manual_clock_set(manual_clock_t *c, const wall_time_t *t)
{
    if (!manual_clock_valid(t)) {
        return false;
    }
    c->base_s = days_from_civil(t->year, t->month, t->day) * 86400 + t->hour * 3600 + t->minute * 60 + t->second;
    c->base_ms = c->clock->now_ms(c->clock->ctx);
    c->set = true;
    c->revision++;
    return true;
}

int64_t manual_clock_local_ms(manual_clock_t *c)
{
    wall_time_t t;
    if (!manual_clock_get(c, &t)) {   /* also folds the elapsed time into the base */
        return 0;
    }
    return c->base_s * 1000 + (uint32_t)(c->clock->now_ms(c->clock->ctx) - c->base_ms);
}

bool manual_clock_restore(manual_clock_t *c, int64_t local_ms)
{
    int year, month, day;
    if (local_ms < 0) {
        return false;
    }
    civil_from_days(local_ms / 86'400'000, &year, &month, &day);
    if (year < MANUAL_CLOCK_YEAR_MIN || year > MANUAL_CLOCK_YEAR_MAX) {
        return false;
    }
    c->base_s = local_ms / 1000;
    c->base_ms = c->clock->now_ms(c->clock->ctx) - (uint32_t)(local_ms % 1000);
    c->set = true;
    return true;
}

bool manual_clock_get(manual_clock_t *c, wall_time_t *out)
{
    if (!c->set) {
        return false;
    }
    uint32_t now_ms = c->clock->now_ms(c->clock->ctx);
    uint32_t whole = (now_ms - c->base_ms) / 1000;   /* unsigned subtraction: safe across the counter wrap */
    c->base_s += whole;
    c->base_ms += whole * 1000;

    int64_t days = c->base_s / 86400;
    int     rem = (int)(c->base_s % 86400);
    civil_from_days(days, &out->year, &out->month, &out->day);
    out->hour = rem / 3600;
    out->minute = rem % 3600 / 60;
    out->second = rem % 60;
    out->weekday = (int)((days % 7 + 11) % 7);   /* 1970-01-01 was a Thursday (4) */
    return true;
}
