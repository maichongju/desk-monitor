/* Whether the chip's clock holds a real time, and from whom. The mark is kept in memory that survives a reset but not a
 * power cut, where anything may be found, so it carries a check value. Pure C, no platform headers. */
#ifndef TIME_MARK_H
#define TIME_MARK_H

#include <stdint.h>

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

#ifdef __cplusplus
}
#endif
#endif
