/* The mark that says whether the chip's clock holds a real time, in memory that may hold anything. */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "time_mark.h"

int main(void)
{
    uint32_t words[TIME_MARK_WORDS];
    memset(words, 0, sizeof words);
    assert(time_mark_read(words) == TIME_MARK_NONE);
    memset(words, 0xFF, sizeof words);
    assert(time_mark_read(words) == TIME_MARK_NONE);
    for (time_mark_t m = TIME_MARK_NONE; m <= TIME_MARK_NETWORK; m++) {
        time_mark_write(words, m);
        assert(time_mark_read(words) == m);
    }
    for (int i = 0; i < TIME_MARK_WORDS; i++) {   /* one flipped bit anywhere */
        time_mark_write(words, TIME_MARK_HAND);
        words[i] ^= 2;
        assert(time_mark_read(words) == TIME_MARK_NONE);
    }
    /* What the chip's clock should be given: by_hand, hand_set, hand_new, network_known, network_new, mark. */
    assert(time_mark_wanted(true, true, true, true, false, TIME_MARK_NETWORK) == TIME_MARK_HAND);     /* "Set" */
    assert(time_mark_wanted(true, true, false, true, true, TIME_MARK_HAND) == TIME_MARK_NONE);       /* stays as set */
    assert(time_mark_wanted(true, true, false, true, false, TIME_MARK_NETWORK) == TIME_MARK_HAND);   /* back to Manual */
    assert(time_mark_wanted(true, false, false, true, true, TIME_MARK_NONE) == TIME_MARK_NETWORK);   /* never set */
    assert(time_mark_wanted(false, true, false, true, false, TIME_MARK_HAND) == TIME_MARK_NETWORK);  /* to Auto */
    assert(time_mark_wanted(false, false, false, true, true, TIME_MARK_NETWORK) == TIME_MARK_NETWORK);
    assert(time_mark_wanted(false, false, false, true, false, TIME_MARK_NETWORK) == TIME_MARK_NONE);
    assert(time_mark_wanted(false, true, false, false, false, TIME_MARK_HAND) == TIME_MARK_NONE);    /* no network yet */

    time_rec_t rec;
    assert(time_rec_in_zone("America/Toronto", 1798830000, &rec));   /* 1 January 2027, 19:00 UTC */
    assert(rec.hour == 14 && rec.minute == 0 && rec.month == 1 && rec.day == 1 && rec.weekday == 5);
    assert(!time_rec_in_zone("", 1798830000, &rec) && rec.hour == -1);
    assert(!time_rec_in_zone("America/Toronto", 0, &rec) && rec.hour == -1);
    puts("PASS");
    return 0;
}
