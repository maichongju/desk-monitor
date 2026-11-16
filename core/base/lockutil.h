/* Taking an optional lock. Code that shares state with another task holds a `const hal_lock_t *` that is nullptr
 * while only one task touches it (the tests, a single-task build); these do nothing then. The locks are plain,
 * not recursive: never take one while holding it, and keep the order net-job lock, then store lock. */
#ifndef LOCKUTIL_H
#define LOCKUTIL_H

#include "hal.h"

static inline void lock_take(const hal_lock_t *l)
{
    if (l != nullptr) {
        l->lock(l->ctx);
    }
}

static inline void lock_give(const hal_lock_t *l)
{
    if (l != nullptr) {
        l->unlock(l->ctx);
    }
}

#endif
