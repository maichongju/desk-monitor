#include "page_pool.h"

void page_pool_init(page_pool_t *pool, int count)
{
    *pool = (page_pool_t){.count = count < 0 ? 0 : count > PAGE_POOL_MAX ? PAGE_POOL_MAX : count};
}

int page_pool_find(const page_pool_t *pool, const void *owner)
{
    for (int i = 0; i < pool->count; i++) {
        if (owner != nullptr && pool->owner[i] == owner) {
            return i;
        }
    }
    return -1;
}

/* Among the buffers whose bit in `skip` is clear: a free one, else the one used longest ago; -1 when all are skipped. */
static int oldest(const page_pool_t *pool, unsigned skip)
{
    int      best = -1;
    uint32_t age = 0;
    for (int i = 0; i < pool->count; i++) {
        if ((skip & (1u << i)) != 0) {
            continue;
        }
        if (pool->owner[i] == nullptr) {
            return i;
        }
        uint32_t since = pool->clock - pool->used[i];   /* right across a wrap of the clock */
        if (best < 0 || since > age) {
            best = i;
            age = since;
        }
    }
    return best;
}

int page_pool_take(page_pool_t *pool, const void *owner, unsigned keep, const void **lost)
{
    *lost = nullptr;
    int slot = page_pool_find(pool, owner);
    if (slot < 0) {
        slot = oldest(pool, keep);
        slot = slot >= 0 ? slot : oldest(pool, 0);
        if (slot < 0) {
            return -1;
        }
        *lost = pool->owner[slot];
        pool->owner[slot] = owner;
    }
    pool->used[slot] = ++pool->clock;
    return slot;
}

void page_pool_drop(page_pool_t *pool, const void *owner)
{
    int slot = page_pool_find(pool, owner);
    if (slot >= 0) {
        pool->owner[slot] = nullptr;
    }
}
