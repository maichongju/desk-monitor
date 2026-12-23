/* Whether the chip's clock holds a real time, and from whom. The mark is kept in memory that survives a reset but not a
 * power cut, where anything may be found, so it carries a check value. Pure C, no platform headers. */
#ifndef TIME_MARK_H
#define TIME_MARK_H

#include <stdint.h>

#include "records.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum : uint8_t {
    TIME_MARK_NONE,      /* the clock holds no real time */
    TIME_MARK_HAND,      /* set in Settings: the time as it reads on the wall, no time zone */
    TIME_MARK_NETWORK    /* from the network: UTC */
} time_mark_t;

constexpr int TIME_MARK_WORDS = 3;

void time_mark_write(uint32_t words[TIME_MARK_WORDS], time_mark_t mark);

/* TIME_MARK_NONE for anything that time_mark_write() did not leave there. */
[[nodiscard]] time_mark_t time_mark_read(const uint32_t words[TIME_MARK_WORDS]);

/* What to write into the chip's clock now; TIME_MARK_NONE leaves it alone. A time set by hand holds the clock while
 * the Clock setting is Manual; otherwise the network's time does. `hand_new`: "Set" was just tapped. `network_new`:
 * the network's time just arrived. `mark` is what the clock holds. */
[[nodiscard]] time_mark_t time_mark_wanted(bool by_hand, bool hand_set, bool hand_new, bool network_known,
                                           bool network_new, time_mark_t mark);

/* The wall clock in the IANA time zone `zone` at `utc_s` (seconds since 1970). False, with `out` saying the time is
 * not known, while the time or the zone is not. */
bool time_rec_in_zone(const char *zone, int64_t utc_s, time_rec_t *out);

#ifdef __cplusplus
}
#endif
#endif
