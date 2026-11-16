#include "clock_sim.h"

/* Windows uses the Win32 calls: clock_gettime and nanosleep would pull libwinpthread-1.dll into the
 * exe, and a different copy of that DLL earlier on PATH stops it from starting. */
#include <stdlib.h>

#include <time.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <pthread.h>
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

static int64_t unix_s(void *ctx)
{
    (void)ctx;
    return (int64_t)time(nullptr);
}

static bool spawn(void *ctx, const char *name, hal_task_fn_t entry, void *arg)
{
    (void)ctx;
    (void)name;
    (void)entry;
    (void)arg;
    return false;
}

/* One detached thread per task, for one-shot jobs such as the city search. Win32 calls on Windows for
 * the same reason as above (no libwinpthread-1.dll); pthreads elsewhere. */
typedef struct {
    hal_task_fn_t entry;
    void         *arg;
} thread_start_t;

#ifdef _WIN32
static DWORD WINAPI thread_main(LPVOID p)
{
    thread_start_t t = *(thread_start_t *)p;
    free(p);
    t.entry(t.arg);
    return 0;
}
#else
static void *thread_main(void *p)
{
    thread_start_t t = *(thread_start_t *)p;
    free(p);
    t.entry(t.arg);
    return nullptr;
}
#endif

static bool spawn_thread(void *ctx, const char *name, hal_task_fn_t entry, void *arg)
{
    (void)ctx;
    (void)name;
    thread_start_t *t = malloc(sizeof *t);
    if (t == nullptr) {
        return false;
    }
    *t = (thread_start_t){.entry = entry, .arg = arg};
#ifdef _WIN32
    HANDLE h = CreateThread(nullptr, 0, thread_main, t, 0, nullptr);
    if (h == nullptr) {
        free(t);
        return false;
    }
    CloseHandle(h);
#else
    pthread_t th;
    if (pthread_create(&th, nullptr, thread_main, t) != 0) {
        free(t);
        return false;
    }
    pthread_detach(th);
#endif
    return true;
}

/* A plain mutex (not recursive), as the board's will be. Never freed: locks live as long as the program. */
typedef struct {
#ifdef _WIN32
    CRITICAL_SECTION cs;
#else
    pthread_mutex_t mu;
#endif
    hal_lock_t lock;
} sim_lock_t;

static void lock_fn(void *ctx)
{
    sim_lock_t *l = ctx;
#ifdef _WIN32
    EnterCriticalSection(&l->cs);
#else
    pthread_mutex_lock(&l->mu);
#endif
}

static void unlock_fn(void *ctx)
{
    sim_lock_t *l = ctx;
#ifdef _WIN32
    LeaveCriticalSection(&l->cs);
#else
    pthread_mutex_unlock(&l->mu);
#endif
}

const hal_lock_t *hal_sim_lock_new(void)
{
    sim_lock_t *l = calloc(1, sizeof *l);
    if (l == nullptr) {
        return nullptr;
    }
#ifdef _WIN32
    InitializeCriticalSection(&l->cs);
#else
    pthread_mutex_init(&l->mu, nullptr);
#endif
    l->lock = (hal_lock_t){.ctx = l, .lock = lock_fn, .unlock = unlock_fn};
    return &l->lock;
}

const hal_runner_t *hal_sim_worker_runner(void)
{
    static const hal_runner_t runner = {.spawn = spawn_thread};
    return &runner;
}

const hal_clock_t *hal_sim_clock(void)
{
    static const hal_clock_t clock = {.now_ms = now_ms, .sleep_ms = sleep_ms, .unix_s = unix_s};
    return &clock;
}

const hal_runner_t *hal_sim_runner(void)
{
    static const hal_runner_t runner = {.spawn = spawn};
    return &runner;
}
