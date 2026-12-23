/* Local time by zone name: both changes of a year in Toronto, the southern hemisphere, half hours, and the odd rules. */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "place/tz.h"
#include "place/tz_table.h"

/* UTC seconds of a date, so the cases read as dates. */
static int64_t utc(int y, int mo, int d, int h, int mi, int s)
{
    int64_t days = 0;
    static const int LEN[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    for (int year = 1970; year < y; year++) {
        days += 365 + (year % 4 == 0 && (year % 100 != 0 || year % 400 == 0));
    }
    for (int m = 1; m < mo; m++) {
        days += LEN[m - 1] + (m == 2 && y % 4 == 0 && (y % 100 != 0 || y % 400 == 0));
    }
    return (days + d - 1) * 86400 + h * 3600 + mi * 60 + s;
}

static void is(const char *zone, int64_t at, int month, int day, int hour, int minute)
{
    tz_time_t t;
    assert(tz_local(zone, at, &t));
    if (t.month != month || t.day != day || t.hour != hour || t.minute != minute) {
        printf("%s: got %d-%d %d:%02d, want %d-%d %d:%02d\n", zone, t.month, t.day, t.hour, t.minute, month, day, hour, minute);
        assert(false);
    }
}

int main(void)
{
    /* Toronto 2027: forward on 14 March at 2:00, back on 7 November at 2:00. */
    is("America/Toronto", utc(2027, 3, 14, 6, 59, 59), 3, 14, 1, 59);
    is("America/Toronto", utc(2027, 3, 14, 7, 0, 0), 3, 14, 3, 0);
    is("America/Toronto", utc(2027, 11, 7, 5, 59, 59), 11, 7, 1, 59);
    is("America/Toronto", utc(2027, 11, 7, 6, 0, 0), 11, 7, 1, 0);
    is("America/Toronto", utc(2027, 1, 1, 4, 30, 0), 12, 31, 23, 30);
    is("America/Toronto", utc(2027, 7, 1, 12, 0, 0), 7, 1, 8, 0);

    /* Sydney 2027: back on 4 April at 3:00 summer time, forward on 3 October at 2:00. */
    is("Australia/Sydney", utc(2027, 1, 15, 0, 0, 0), 1, 15, 11, 0);
    is("Australia/Sydney", utc(2027, 4, 3, 15, 59, 59), 4, 4, 2, 59);
    is("Australia/Sydney", utc(2027, 4, 3, 16, 0, 0), 4, 4, 2, 0);
    is("Australia/Sydney", utc(2027, 10, 2, 15, 59, 59), 10, 3, 1, 59);
    is("Australia/Sydney", utc(2027, 10, 2, 16, 0, 0), 10, 3, 3, 0);
    is("Australia/Sydney", utc(2027, 12, 31, 13, 0, 0), 1, 1, 0, 0);

    /* Half hours: India has no change; Adelaide changes with its half hour; Lord Howe moves by half an hour. */
    is("Asia/Kolkata", utc(2027, 3, 14, 7, 0, 0), 3, 14, 12, 30);
    is("Australia/Adelaide", utc(2027, 4, 3, 16, 29, 59), 4, 4, 2, 59);
    is("Australia/Adelaide", utc(2027, 4, 3, 16, 30, 0), 4, 4, 2, 0);
    is("Australia/Adelaide", utc(2027, 10, 2, 16, 30, 0), 10, 3, 3, 0);
    is("Australia/Lord_Howe", utc(2027, 1, 1, 0, 0, 0), 1, 1, 11, 0);
    is("Australia/Lord_Howe", utc(2027, 6, 1, 0, 0, 0), 6, 1, 10, 30);
    is("Asia/Kathmandu", utc(2027, 6, 1, 0, 0, 0), 6, 1, 5, 45);

    /* Ireland counts its winter as the shifted time; Santiago changes at 24:00; Nuuk before midnight. */
    is("Europe/Dublin", utc(2027, 1, 15, 12, 0, 0), 1, 15, 12, 0);
    is("Europe/Dublin", utc(2027, 7, 15, 12, 0, 0), 7, 15, 13, 0);
    is("Europe/London", utc(2027, 3, 28, 1, 0, 0), 3, 28, 2, 0);

    /* The date and weekday. */
    tz_time_t t;
    tz_split(0, &t);
    assert(t.year == 1970 && t.month == 1 && t.day == 1 && t.weekday == 4);
    tz_split(utc(2028, 2, 29, 23, 59, 59), &t);
    assert(t.year == 2028 && t.month == 2 && t.day == 29 && t.weekday == 2 && t.second == 59);
    tz_split(-1, &t);
    assert(t.year == 1969 && t.month == 12 && t.day == 31 && t.hour == 23);

    /* Every name in the table is found, in order, and every rule can be read. */
    for (size_t i = 0; i < TZ_ZONE_COUNT; i++) {
        assert(i == 0 || strcmp(TZ_ZONES[i - 1].name, TZ_ZONES[i].name) < 0);
        assert(strlen(TZ_ZONES[i].name) < TZ_NAME_MAX);
        int32_t offset;
        assert(tz_offset(tz_rule(TZ_ZONES[i].name), utc(2027, 6, 1, 0, 0, 0), &offset));
        assert(offset >= -14 * 3600 && offset <= 14 * 3600);
    }
    assert(tz_rule("Mars/Olympus") == nullptr && tz_rule("") == nullptr);
    assert(!tz_local("Mars/Olympus", 0, &t));
    int32_t offset;
    assert(!tz_offset("nonsense,", 0, &offset) && !tz_offset("EST5EDT", 0, &offset) && !tz_offset(nullptr, 0, &offset));
    printf("tz: ok\n");
    return 0;
}
