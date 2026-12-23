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
    puts("PASS");
    return 0;
}
