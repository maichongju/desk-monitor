#include "time_mark.h"

#include "place/tz.h"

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

time_mark_t time_mark_wanted(bool by_hand, bool hand_set, bool hand_new, bool network_known, bool network_new,
                             time_mark_t mark)
{
    if (hand_new) {
        return TIME_MARK_HAND;
    }
    if (by_hand && hand_set) {
        return mark == TIME_MARK_HAND ? TIME_MARK_NONE : TIME_MARK_HAND;
    }
    if (network_known && (network_new || mark != TIME_MARK_NETWORK)) {
        return TIME_MARK_NETWORK;
    }
    return TIME_MARK_NONE;
}

bool time_rec_in_zone(const char *zone, int64_t utc_s, time_rec_t *out)
{
    *out = (time_rec_t){.hour = -1};
    tz_time_t t;
    if (utc_s <= 0 || !tz_local(zone, utc_s, &t)) {
        return false;
    }
    *out = (time_rec_t){.hour = (int8_t)t.hour, .minute = (int8_t)t.minute, .weekday = (int8_t)t.weekday,
                        .month = (int8_t)t.month, .day = (int8_t)t.day};
    return true;
}
