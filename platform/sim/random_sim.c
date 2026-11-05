#include "random_sim.h"

#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>

static bool fill(void *ctx, void *buf, size_t len)
{
    (void)ctx;
    return len <= 0xFFFFFFFFu && BCryptGenRandom(nullptr, buf, (ULONG)len, BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0;
}
#else
#include <stdio.h>

static bool fill(void *ctx, void *buf, size_t len)
{
    (void)ctx;
    FILE *f = fopen("/dev/urandom", "rb");
    if (f == nullptr) {
        return false;
    }
    bool ok = fread(buf, 1, len, f) == len;
    fclose(f);
    return ok;
}
#endif

const hal_random_t *hal_sim_random(void)
{
    static const hal_random_t r = {.ctx = nullptr, .fill = fill};
    return &r;
}
