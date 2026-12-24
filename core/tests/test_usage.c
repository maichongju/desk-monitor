#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "system/usage.h"

/* Sunday 17 January 2027, 09:00 UTC: the reset of a made-up week. */
constexpr int64_t WEEK_END = 1'800'176'400;
constexpr int64_t DAY = 86400;

static usage_service_t service(int session, int week, int64_t read_at)
{
    usage_service_t s = {.have = true, .read_at = read_at};
    if (session >= 0) {
        s.session = (usage_window_t){true, (uint8_t)session, read_at + 4 * 3600 + 20 * 60};
    }
    if (week >= 0) {
        s.week = (usage_window_t){true, (uint8_t)week, WEEK_END};
    }
    return s;
}

static void test_record(void)
{
    usage_rec_t u = {.sent_at = 1000};
    assert(usage_count(&u) == 0 && usage_age_s(&u, 5000) == 0);
    u.service[USAGE_CLAUDE] = service(1, 1, 990);
    u.service[USAGE_CODEX] = service(1, 1, 400);
    assert(usage_count(&u) == 2 && usage_now(&u, 5999) == 1005 && usage_age_s(&u, 5000) == 605);
    assert(strcmp(usage_name(USAGE_CLAUDE), "Claude") == 0 && strcmp(usage_name(USAGE_CODEX), "ChatGPT") == 0);
}

static void test_home_window_and_resets(void)
{
    int64_t now = WEEK_END - 3 * DAY;
    static const struct {
        int  session, week;
        bool shows_week;
    } CASES[] = {{11, 62, false}, {11, 79, false}, {11, 80, true}, {90, 85, false}, {85, 85, false}, {-1, 10, true}, {95, -1, false}};
    for (size_t i = 0; i < sizeof CASES / sizeof CASES[0]; i++) {
        usage_service_t s = service(CASES[i].session, CASES[i].week, now);
        assert(usage_shows_week(&s, now) == CASES[i].shows_week);
    }
    usage_service_t s = service(50, 81, now);
    assert(usage_pct(&s.session, s.session.resets_at - 1) == 50);
    assert(usage_passed(&s.session, s.session.resets_at) && usage_pct(&s.session, s.session.resets_at) == -1);
    assert(usage_shows_week(&s, s.session.resets_at));
    assert(!usage_shows_week(&s, WEEK_END));   /* both unknown: the 5 hours, which say "Has reset" */
    s.session.resets_at = 0;
    assert(usage_pct(&s.session, WEEK_END) == 50);   /* without a time nothing passes */
}

static void test_estimate(void)
{
    int64_t when = 0;
    /* Four days gone, 80 percent: used up after five days, on Friday. */
    usage_service_t s = service(1, 80, WEEK_END - 3 * DAY);
    assert(usage_estimate(&s, s.read_at, &when) == USAGE_ESTIMATE_RUNS_OUT && when == WEEK_END - 2 * DAY);
    char words[64];
    usage_estimate_text(words, sizeof words, &s, s.read_at, nullptr, 0);
    assert(strcmp(words, "At this rate the week is used up on Friday") == 0);
    /* The day it named has passed without a new number. */
    assert(usage_estimate(&s, when, &when) == USAGE_ESTIMATE_NONE);
    s.week.pct = 57;   /* 4 days for 57 percent: lasts */
    assert(usage_estimate(&s, s.read_at, &when) == USAGE_ESTIMATE_NONE);
    s.week.pct = 58;
    assert(usage_estimate(&s, s.read_at, &when) == USAGE_ESTIMATE_RUNS_OUT);
    /* Not in the first day, however fast. */
    s = service(1, 90, WEEK_END - 6 * DAY - 1);
    assert(usage_estimate(&s, s.read_at, &when) == USAGE_ESTIMATE_NONE);
    s.read_at = WEEK_END - 6 * DAY;
    assert(usage_estimate(&s, s.read_at, &when) == USAGE_ESTIMATE_RUNS_OUT);
    s.week.pct = 100;
    assert(usage_estimate(&s, s.read_at, &when) == USAGE_ESTIMATE_USED_UP);
    assert(usage_estimate(&s, WEEK_END, &when) == USAGE_ESTIMATE_NONE);
    s.week.pct = 0;
    assert(usage_estimate(&s, s.read_at, &when) == USAGE_ESTIMATE_NONE);
    s.week.have = false;
    assert(usage_estimate(&s, s.read_at, &when) == USAGE_ESTIMATE_NONE);
}

static void test_local_time(void)
{
    time_rec_t t;
    usage_local(nullptr, 0, WEEK_END, &t);
    assert(t.weekday == 0 && t.hour == 9 && t.minute == 0);
    usage_local("", -5 * 3600, WEEK_END, &t);   /* no zone: the clock's own offset */
    assert(t.weekday == 0 && t.hour == 4);
    usage_local("America/Toronto", 3600, WEEK_END, &t);   /* the zone wins */
    assert(t.weekday == 0 && t.hour == 4);

    time_rec_t shown = {.hour = 4, .minute = 1};
    assert(usage_offset(&shown, WEEK_END) == -5 * 3600);
    shown = (time_rec_t){.hour = 14, .minute = 29};
    assert(usage_offset(&shown, WEEK_END) == 5 * 3600 + 30 * 60);
    shown = (time_rec_t){.hour = 22, .minute = 0};   /* the day before */
    assert(usage_offset(&shown, WEEK_END) == 13 * 3600);
    shown.hour = -1;
    assert(usage_offset(&shown, WEEK_END) == 0);
}

static void test_status_and_age(void)
{
    usage_rec_t u = {.sent_at = 1000, .linked = true, .status = {USAGE_STATUS_DOWN, USAGE_STATUS_OK}};
    assert(usage_status(&u, USAGE_CLAUDE, 0) == USAGE_STATUS_DOWN);
    assert(usage_status(&u, USAGE_CODEX, USAGE_STATUS_OLD_AFTER_S * 1000) == USAGE_STATUS_OK);
    assert(usage_status(&u, USAGE_CLAUDE, (USAGE_STATUS_OLD_AFTER_S + 1) * 1000) == USAGE_STATUS_UNKNOWN);
    u.linked = false;
    assert(usage_status(&u, USAGE_CLAUDE, 0) == USAGE_STATUS_UNKNOWN);
    assert(usage_status_bad(USAGE_STATUS_PROBLEM) && usage_status_bad(USAGE_STATUS_DOWN));
    assert(!usage_status_bad(USAGE_STATUS_OK) && !usage_status_bad(USAGE_STATUS_UNKNOWN));

    char words[40];
    usage_service_t s = service(1, 1, 100'000);
    static const struct { int64_t age; const char *words; } AGES[] = {
        {-5, "just now"}, {59, "just now"}, {60, "1 min ago"}, {3599, "59 min ago"},
        {2 * 3600 + 45 * 60 + 30, "2h 45m ago"}, {2 * DAY + 5, "2 days ago"}};
    for (size_t i = 0; i < sizeof AGES / sizeof AGES[0]; i++) {
        usage_age_words(words, sizeof words, &s, s.read_at + AGES[i].age);
        assert(strcmp(words, AGES[i].words) == 0);
    }
}

static void test_words(void)
{
    char words[64];
    int64_t now = WEEK_END - 3 * DAY;   /* Thursday 09:00 */
    usage_service_t s = service(11, 62, now);
    usage_home_reset(words, sizeof words, &s.session, false, now, nullptr, 0, true);
    assert(strcmp(words, "Resets 13:20") == 0);
    usage_home_reset(words, sizeof words, &s.session, false, now, nullptr, 0, false);
    assert(strcmp(words, "Resets 1:20 PM") == 0);
    usage_home_reset(words, sizeof words, &s.week, true, now, nullptr, 0, true);
    assert(strcmp(words, "Resets Sun") == 0);
    usage_page_reset(words, sizeof words, &s.session, false, now, nullptr, 0, true);
    assert(strcmp(words, "Resets 13:20, in 4h 20m") == 0);
    usage_page_reset(words, sizeof words, &s.session, false, s.session.resets_at - 61, nullptr, 0, true);
    assert(strcmp(words, "Resets 13:20, in 2m") == 0);
    usage_page_reset(words, sizeof words, &s.week, true, now, nullptr, 0, true);
    assert(strcmp(words, "Resets Sunday 09:00") == 0);
    usage_page_reset(words, sizeof words, &s.week, true, WEEK_END, nullptr, 0, true);
    assert(strcmp(words, "Has reset") == 0);
    s.week.resets_at = 0;
    usage_home_reset(words, sizeof words, &s.week, true, now, nullptr, 0, true);
    assert(words[0] == '\0');

    usage_old_note(words, sizeof words, USAGE_OLD_AFTER_S);
    assert(words[0] == '\0');
    usage_old_note(words, sizeof words, 35 * 60);
    assert(strcmp(words, "Updated 35 min ago") == 0);
    usage_old_note(words, sizeof words, 2 * 3600 + 45 * 60 + 30);
    assert(strcmp(words, "Updated 2h 45m ago") == 0);
    usage_old_note(words, sizeof words, 2 * DAY + 5);
    assert(strcmp(words, "Updated 2 days ago") == 0);
}

int main(void)
{
    test_record();
    test_home_window_and_resets();
    test_estimate();
    test_local_time();
    test_words();
    test_status_and_age();
    puts("ok");
    return 0;
}
