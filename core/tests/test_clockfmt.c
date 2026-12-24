#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "clockfmt.h"

static void check(int h, int m, bool use24, const char *want, const char *want_suffix)
{
    char buf[16], suf[4];
    clockfmt_time(buf, sizeof buf, suf, sizeof suf, h, m, use24);
    if (strcmp(buf, want) || strcmp(suf, want_suffix)) {
        printf("FAIL %d:%02d use24=%d got '%s' '%s' want '%s' '%s'\n", h, m, use24, buf, suf, want, want_suffix);
        assert(0);
    }
}

int main(void)
{
    check(7, 5, true, "07:05", "");
    check(0, 0, true, "00:00", "");
    check(23, 59, true, "23:59", "");

    check(7, 5, false, "7:05", "AM");
    check(0, 0, false, "12:00", "AM");
    check(12, 0, false, "12:00", "PM");
    check(13, 30, false, "1:30", "PM");
    check(23, 59, false, "11:59", "PM");

    /* Invalid input shows dashes, never a wrong time. */
    check(24, 0, true, "--:--", "");
    check(-1, 0, false, "--:--", "");
    check(5, 60, true, "--:--", "");

    /* NULL suffix is allowed. */
    char buf[16];
    clockfmt_time(buf, sizeof buf, NULL, 0, 15, 4, false);
    assert(!strcmp(buf, "3:04"));

    static const struct {
        uint32_t    ms;
        const char *want;
    } AGES[] = {{0, ""}, {59'999, ""}, {60'000, "1 min"}, {35 * 60'000, "35 min"}, {3'599'999, "59 min"}, {3'600'000, "1 h"},
                {86'399'999, "23 h"}, {86'400'000, "1 day"}, {3 * 86'400'000u, "3 days"}};
    for (size_t i = 0; i < sizeof AGES / sizeof AGES[0]; i++) {
        clockfmt_age(buf, sizeof buf, AGES[i].ms);
        assert(!strcmp(buf, AGES[i].want));
    }

    char note[40];
    clockfmt_old_note(note, sizeof note, 35 * 60'000, false);
    assert(!strcmp(note, "Updated 35 min ago"));
    clockfmt_old_note(note, sizeof note, 35 * 60'000, true);
    assert(!strcmp(note, "No Wi-Fi, 35 min"));
    clockfmt_old_note(note, sizeof note, 0, true);
    assert(!strcmp(note, "No Wi-Fi"));

    assert(!strcmp(clockfmt_weekday(0), "Sunday") && !strcmp(clockfmt_weekday(6), "Saturday"));
    assert(!strcmp(clockfmt_weekday(7), "") && !strcmp(clockfmt_weekday(-1), ""));
    assert(!strcmp(clockfmt_month(1), "January") && !strcmp(clockfmt_month(11), "November"));
    assert(!strcmp(clockfmt_month(0), "") && !strcmp(clockfmt_month(13), ""));

    printf("test_clockfmt: ok\n");
    return 0;
}
