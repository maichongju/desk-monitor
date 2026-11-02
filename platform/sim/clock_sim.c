#include "clock_sim.h"

/* Windows uses the Win32 calls: clock_gettime and nanosleep would pull libwinpthread-1.dll into the
 * exe, and a different copy of that DLL earlier on PATH stops it from starting. */
#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#endif

static uint32_t now_ms(void *ctx)
{
    (void)ctx;
#ifdef _WIN32
    static ULONGLONG origin;
    ULONGLONG t = GetTickCount64();
    if (origin == 0) {
        origin = t;
    }
    return (uint32_t)(t - origin);
#else
    static struct timespec origin;
    static bool have_origin;
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    if (!have_origin) {
        origin = t;
        have_origin = true;
    }
    return (uint32_t)((int64_t)(t.tv_sec - origin.tv_sec) * 1000 + (t.tv_nsec - origin.tv_nsec) / 1'000'000);
#endif
}

static void sleep_ms(void *ctx, uint32_t ms)
{
    (void)ctx;
#ifdef _WIN32
    Sleep(ms);
#else
    struct timespec d = {.tv_sec = ms / 1000, .tv_nsec = (long)(ms % 1000) * 1'000'000L};
    nanosleep(&d, nullptr);
#endif
}

static bool spawn(void *ctx, const char *name, hal_task_fn_t entry, void *arg)
{
    (void)ctx;
    (void)name;
    (void)entry;
    (void)arg;
    return false;
}

const hal_clock_t *hal_sim_clock(void)
{
    static const hal_clock_t clock = {.now_ms = now_ms, .sleep_ms = sleep_ms};
    return &clock;
}

const hal_runner_t *hal_sim_runner(void)
{
    static const hal_runner_t runner = {.spawn = spawn};
    return &runner;
}
