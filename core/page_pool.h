/* Which pages hold one of the few full-screen backgrounds (ui/block.c). A page takes a buffer when it is about to be
 * drawn and keeps it until another page needs it. Pure C, no LVGL, no platform headers. */
#ifndef PAGE_POOL_H
#define PAGE_POOL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

constexpr int PAGE_POOL_MAX = 4;

typedef struct {
    const void *owner[PAGE_POOL_MAX];   /* nullptr: free */
    uint32_t    used[PAGE_POOL_MAX];    /* when last asked for, by `clock` */
    uint32_t    clock;
    int         count;                  /* buffers there are */
} page_pool_t;

void page_pool_init(page_pool_t *pool, int count);

/* The buffer of `owner`, or -1. Does not count as a use. */
[[nodiscard]] int page_pool_find(const page_pool_t *pool, const void *owner);

/* The buffer for `owner`: the one it holds, else a free one, else the one asked for longest ago among those whose bit in
 * `keep` is clear (among all when every bit is set). `lost` gets the owner the buffer was taken from, else nullptr. */
[[nodiscard]] int page_pool_take(page_pool_t *pool, const void *owner, unsigned keep, const void **lost);

/* Gives back what `owner` holds, if anything. */
void page_pool_drop(page_pool_t *pool, const void *owner);

#ifdef __cplusplus
}
#endif
#endif
