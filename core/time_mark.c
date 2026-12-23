#include "time_mark.h"

constexpr uint32_t MAGIC = 0x74696D65;   /* "time" */

void time_mark_write(uint32_t words[TIME_MARK_WORDS], time_mark_t mark)
{
    words[0] = MAGIC;
    words[1] = mark;
    words[2] = ~(MAGIC ^ (uint32_t)mark);
}

time_mark_t time_mark_read(const uint32_t words[TIME_MARK_WORDS])
{
    bool sound = words[0] == MAGIC && words[1] <= TIME_MARK_NETWORK && words[2] == ~(MAGIC ^ words[1]);
    return sound ? (time_mark_t)words[1] : TIME_MARK_NONE;
}
