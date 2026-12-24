#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "home_text.h"

static const char *line(int code, int until, bool use24)
{
    static char buf[40];
    home_weather_line(buf, sizeof buf, (opt_i16_t){code >= 0, (int16_t)code}, (opt_i16_t){true, 1},
                      (opt_i16_t){until >= 0, (int16_t)until}, use24);
    return buf;
}

static const char *done(int now, int remaining, bool use24)
{
    static char buf[40];
    home_done_line(buf, sizeof buf, now, remaining, use24, false);
    return buf;
}

int main(void)
{
    assert(!strcmp(line(73, 22 * 60, true), "Snow until 22:00"));
    assert(!strcmp(line(71, 22 * 60, false), "Snow until 10 PM"));
    assert(!strcmp(line(53, 0, true), "Drizzle until 00:00") && !strcmp(line(53, 0, false), "Drizzle until 12 AM"));
    assert(!strcmp(line(95, 9 * 60 + 30, false), "Storm until 9:30 AM"));   /* a place half an hour off */
    assert(!strcmp(line(67, 780, true), "Sleet until 13:00") && !strcmp(line(81, 780, true), "Rain until 13:00"));
    assert(!strcmp(line(73, -1, true), "Snow"));            /* no end in sight: the condition */
    assert(!strcmp(line(2, 780, true), "Partly cloudy"));   /* nothing falls */
    assert(!strcmp(line(-1, -1, true), "--"));

    assert(!strcmp(done(17 * 60 + 48, 83, true), "Done at 19:11"));
    assert(!strcmp(done(17 * 60 + 48, 83, false), "Done at 7:11 PM"));
    assert(!strcmp(done(23 * 60, 59, true), "Done at 23:59"));
    assert(!strcmp(done(23 * 60, 60, true), "Done tomorrow, 00:00"));
    assert(!strcmp(done(23 * 60, 26 * 60, true), "Done in 2 days"));
    assert(!strcmp(done(-1, 83, true), "") && !strcmp(done(60, -1, true), ""));
    char half[40];
    home_done_line(half, sizeof half, 23 * 60, 60, true, true);
    assert(!strcmp(half, "Done at 00:00"));
    home_done_line(half, sizeof half, 17 * 60 + 48, 83, false, true);
    assert(!strcmp(half, "Done 7:11 PM"));
    home_done_line(half, sizeof half, 23 * 60, 26 * 60, false, true);
    assert(!strcmp(half, "Done in 2 days"));
    printf("test_home_text: ok\n");
    return 0;
}
