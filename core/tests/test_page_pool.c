#include <assert.h>
#include <stdio.h>

#include "page_pool.h"

int main(void)
{
    static const char PAGE[5];
    page_pool_t pool;
    const void *lost = &PAGE[4];
    page_pool_init(&pool, 3);

    /* free buffers are taken first and nobody loses one */
    for (int i = 0; i < 3; i++) {
        assert(page_pool_take(&pool, &PAGE[i], 0, &lost) == i && lost == nullptr);
    }
    /* asking again gives the same one, and counts as a use */
    assert(page_pool_take(&pool, &PAGE[0], 0, &lost) == 0 && lost == nullptr);
    assert(page_pool_find(&pool, &PAGE[0]) == 0 && page_pool_find(&pool, &PAGE[3]) == -1);

    /* the one used longest ago goes: page 1 */
    assert(page_pool_take(&pool, &PAGE[3], 0, &lost) == 1 && lost == &PAGE[1]);
    assert(page_pool_find(&pool, &PAGE[1]) == -1);

    /* a kept one does not go, however old: page 2 is the oldest, so page 0 goes */
    assert(page_pool_take(&pool, &PAGE[4], 1u << 2, &lost) == 0 && lost == &PAGE[0]);

    /* all kept: the oldest goes all the same */
    assert(page_pool_take(&pool, &PAGE[1], 7u, &lost) == 2 && lost == &PAGE[2]);

    /* a dropped buffer is free again, and taken before any other */
    page_pool_drop(&pool, &PAGE[3]);
    page_pool_drop(&pool, &PAGE[3]);
    assert(page_pool_find(&pool, &PAGE[3]) == -1);
    assert(page_pool_take(&pool, &PAGE[2], 0, &lost) == 1 && lost == nullptr);

    /* across a wrap of the clock the order stays */
    page_pool_init(&pool, 2);
    pool.clock = UINT32_MAX - 1;
    (void)page_pool_take(&pool, &PAGE[0], 0, &lost);
    (void)page_pool_take(&pool, &PAGE[1], 0, &lost);
    assert(page_pool_take(&pool, &PAGE[2], 0, &lost) == 0 && lost == &PAGE[0]);

    /* no buffers at all */
    page_pool_init(&pool, 0);
    assert(page_pool_take(&pool, &PAGE[0], 0, &lost) == -1);
    printf("test_page_pool: ok\n");
    return 0;
}
