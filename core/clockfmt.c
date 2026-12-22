#include "clockfmt.h"

#include <stdio.h>

void clockfmt_time(char *buf, size_t n, char *suffix, size_t suffix_n, int hour, int minute, bool use24)
{
    if (suffix && suffix_n) {
        suffix[0] = '\0';
    }
    if (hour < 0 || hour > 23 || minute < 0 || minute > 59) {
        snprintf(buf, n, "--:--");
        return;
    }
    if (use24) {
        snprintf(buf, n, "%02d:%02d", hour, minute);
        return;
    }
    int h12 = hour % 12;
    if (h12 == 0) {
        h12 = 12;
    }
    snprintf(buf, n, "%d:%02d", h12, minute);
    if (suffix && suffix_n) {
        snprintf(suffix, suffix_n, "%s", hour < 12 ? "AM" : "PM");
    }
}

void clockfmt_age(char *buf, size_t n, uint32_t age_ms)
{
    unsigned minutes = (unsigned)(age_ms / 60'000), hours = minutes / 60, days = hours / 24;
    if (minutes == 0) {
        snprintf(buf, n, "%s", "");
    } else if (hours == 0) {
        snprintf(buf, n, "%u min", minutes);
    } else if (days == 0) {
        snprintf(buf, n, "%u h", hours);
    } else {
        snprintf(buf, n, days == 1 ? "%u day" : "%u days", days);
    }
}

void clockfmt_old_note(char *buf, size_t n, uint32_t age_ms, bool no_wifi)
{
    char age[16];
    clockfmt_age(age, sizeof age, age_ms);
    if (no_wifi) {
        snprintf(buf, n, age[0] != '\0' ? "No Wi-Fi, %s" : "No Wi-Fi", age);
    } else {
        snprintf(buf, n, age[0] != '\0' ? "Updated %s ago" : "Updated just now", age);
    }
}

const char *clockfmt_weekday(int weekday)
{
    static const char *const NAMES[7] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
    return weekday >= 0 && weekday < 7 ? NAMES[weekday] : "";
}

const char *clockfmt_month(int month)
{
    static const char *const NAMES[12] = {"January", "February", "March",     "April",   "May",      "June",
                                          "July",    "August",   "September", "October", "November", "December"};
    return month >= 1 && month <= 12 ? NAMES[month - 1] : "";
}
