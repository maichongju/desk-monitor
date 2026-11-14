#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "base/scheduler.h"

typedef struct {
    int  runs;
    bool ok;
} job_t;

static bool job_run(void *user)
{
    job_t *j = user;
    j->runs++;
    return j->ok;
}

/* ---- fake platform ---- */

static uint32_t fake_now;
static int      sleeps;
static uint32_t slept_ms;
static sched_t *stop_target;
static int      stop_after_sleeps;

static uint32_t clk_now(void *ctx)
{
    (void)ctx;
    return fake_now;
}

static void clk_sleep(void *ctx, uint32_t ms)
{
    (void)ctx;
    sleeps++;
    slept_ms += ms;
    fake_now += ms;
    if (stop_target && sleeps >= stop_after_sleeps) {
        sched_stop(stop_target);
    }
}

static hal_task_fn_t spawned_entry;
static void         *spawned_arg;
static bool          spawn_ok = true;

static bool runner_spawn(void *ctx, const char *name, hal_task_fn_t entry, void *arg)
{
    (void)ctx;
    assert(strcmp(name, "sched") == 0);
    spawned_entry = entry;
    spawned_arg = arg;
    return spawn_ok;
}

static int lock_depth;

static void lock_fn(void *ctx)
{
    (void)ctx;
    lock_depth++;
}

static void unlock_fn(void *ctx)
{
    (void)ctx;
    lock_depth--;
}

static void test_backoff(void)
{
    assert(sched_backoff_ms(0) == 0);
    assert(sched_backoff_ms(1) == 30'000);
    assert(sched_backoff_ms(2) == 60'000);
    assert(sched_backoff_ms(3) == 120'000);
    assert(sched_backoff_ms(5) == 480'000);
    assert(sched_backoff_ms(6) == 900'000);
    assert(sched_backoff_ms(7) == 900'000);
    assert(sched_backoff_ms(1000) == 900'000);
}

static void test_periodic(void)
{
    sched_t s;
    sched_init(&s, nullptr);
    job_t j = {.ok = true};
    int id = sched_add(&s, &(sched_spec_t){.name = "a", .run = job_run, .user = &j, .period_ms = 1000}, 100);
    assert(id == 0);

    /* Due at once; runs once, then waits a full period. */
    assert(sched_step(&s, 100) == 1000);
    assert(j.runs == 1);
    assert(sched_step(&s, 600) == 500);
    assert(j.runs == 1);
    assert(sched_step(&s, 1099) == 1);
    assert(j.runs == 1);
    assert(sched_step(&s, 1100) == 1000);
    assert(j.runs == 2);

    /* Never sleeps longer than the idle wait, however far away the next job is. */
    job_t slow = {.ok = true};
    assert(sched_add(&s, &(sched_spec_t){.run = job_run, .user = &slow, .period_ms = 3'600'000}, 1100) == 1);
    assert(sched_step(&s, 1100) == 1000);   /* runs the slow job; "a" is due in 1000 */
    assert(slow.runs == 1);
    assert(sched_step(&s, 1150) == 950);
}

static void test_first_delay_and_order(void)
{
    sched_t s;
    sched_init(&s, nullptr);
    job_t a = {.ok = true}, b = {.ok = true};
    assert(sched_add(&s, &(sched_spec_t){.run = job_run, .user = &a, .period_ms = 5000, .first_delay_ms = 300}, 0) == 0);
    assert(sched_add(&s, &(sched_spec_t){.run = job_run, .user = &b, .period_ms = 5000, .first_delay_ms = 100}, 0) == 1);

    assert(sched_step(&s, 50) == 50);   /* nothing due; b is next */
    assert(a.runs == 0 && b.runs == 0);

    /* Both overdue at t=400: one job per step, the one waiting longest first (b, 300 late vs a, 100). */
    assert(sched_step(&s, 400) == 0);
    assert(b.runs == 1 && a.runs == 0);
    assert(sched_step(&s, 400) == 1000);
    assert(a.runs == 1 && b.runs == 1);
}

static void test_failure_backoff(void)
{
    sched_t s;
    sched_init(&s, nullptr);

    /* Failures back off 30 s, 60 s, 120 s while the period is shorter. */
    job_t k = {.ok = false};
    int kid = sched_add(&s, &(sched_spec_t){.run = job_run, .user = &k, .period_ms = 5'000}, 0);
    sched_step(&s, 0);
    assert(k.runs == 1 && sched_failures(&s, kid) == 1);
    assert(sched_step(&s, 29'999) == 1);
    assert(k.runs == 1);
    sched_step(&s, 30'000);
    assert(k.runs == 2 && sched_failures(&s, kid) == 2);
    assert(sched_step(&s, 89'999) == 1);   /* next at 30 s + 60 s */
    assert(k.runs == 2);
    sched_step(&s, 90'000);
    assert(k.runs == 3);

    /* Success clears the failures and returns to the normal period. */
    k.ok = true;
    sched_step(&s, 90'000 + 120'000);
    assert(k.runs == 4 && sched_failures(&s, kid) == 0);
    assert(sched_step(&s, 210'000 + 4'999) == 1);
    assert(k.runs == 4);

    /* A period longer than the back-off wins. */
    sched_t s2;
    sched_init(&s2, nullptr);
    job_t j = {.ok = false};
    assert(sched_add(&s2, &(sched_spec_t){.run = job_run, .user = &j, .period_ms = 600'000}, 0) == 0);
    sched_step(&s2, 0);
    assert(sched_step(&s2, 100'000) == SCHED_IDLE_WAIT_MS && j.runs == 1);
    sched_step(&s2, 600'000);
    assert(j.runs == 2);

    assert(sched_failures(&s, 5) == -1 && sched_failures(&s, -1) == -1);
}

static void test_enable_trigger_and_limits(void)
{
    sched_t s;
    sched_init(&s, nullptr);
    job_t j = {.ok = false};
    int id = sched_add(&s, &(sched_spec_t){.run = job_run, .user = &j, .period_ms = 10'000}, 0);

    sched_step(&s, 0);
    assert(j.runs == 1 && sched_failures(&s, id) == 1);

    /* Trigger runs it now but keeps the failure count. */
    assert(sched_trigger(&s, id, 1000));
    sched_step(&s, 1000);
    assert(j.runs == 2 && sched_failures(&s, id) == 2);

    /* Disabled jobs never run, even when triggered. */
    assert(sched_enable(&s, id, false, 2000));
    assert(sched_trigger(&s, id, 2000));
    assert(sched_step(&s, 2000) == SCHED_IDLE_WAIT_MS);
    assert(sched_step(&s, 999'999) == SCHED_IDLE_WAIT_MS);
    assert(j.runs == 2);

    /* Enabling runs it now and forgets old failures. */
    assert(sched_enable(&s, id, true, 5000));
    assert(sched_failures(&s, id) == 0);
    sched_step(&s, 5000);
    assert(j.runs == 3);

    assert(!sched_trigger(&s, 3, 0));
    assert(!sched_enable(&s, -1, true, 0));

    /* Invalid specs and a full table. */
    assert(sched_add(&s, nullptr, 0) == -1);
    assert(sched_add(&s, &(sched_spec_t){.run = nullptr, .period_ms = 1}, 0) == -1);
    assert(sched_add(&s, &(sched_spec_t){.run = job_run, .period_ms = 0}, 0) == -1);
    for (int i = 1; i < SCHED_MAX_JOBS; i++) {
        assert(sched_add(&s, &(sched_spec_t){.run = job_run, .user = &j, .period_ms = 1}, 0) == i);
    }
    assert(sched_add(&s, &(sched_spec_t){.run = job_run, .user = &j, .period_ms = 1}, 0) == -1);
}

static void test_pause(void)
{
    sched_t s;
    sched_init(&s, nullptr);
    job_t j = {.ok = true};
    int id = sched_add(&s, &(sched_spec_t){.run = job_run, .user = &j, .period_ms = 10'000}, 0);

    sched_step(&s, 0);
    assert(j.runs == 1);

    /* Paused: never runs, even long after it came due. */
    assert(sched_pause(&s, id, true));
    assert(sched_step(&s, 50'000) == SCHED_IDLE_WAIT_MS);
    assert(j.runs == 1);

    /* Resumed after it came due: runs at once, once. */
    assert(sched_pause(&s, id, false));
    sched_step(&s, 50'000);
    assert(j.runs == 2);
    sched_step(&s, 50'001);
    assert(j.runs == 2);

    /* Paused and resumed before it came due: no extra run, the old timer stands. */
    assert(sched_pause(&s, id, true));
    assert(sched_pause(&s, id, false));
    sched_step(&s, 55'000);
    assert(j.runs == 2);
    sched_step(&s, 60'000);
    assert(j.runs == 3);

    /* Pause does not enable a disabled job. */
    assert(sched_enable(&s, id, false, 60'000));
    assert(sched_pause(&s, id, false));
    sched_step(&s, 999'999);
    assert(j.runs == 3);

    assert(!sched_pause(&s, 5, true));
}

static void test_wrap(void)
{
    sched_t s;
    sched_init(&s, nullptr);
    job_t j = {.ok = true};
    uint32_t t0 = 0xFFFFFF00u;
    assert(sched_add(&s, &(sched_spec_t){.run = job_run, .user = &j, .period_ms = 1000}, t0) == 0);
    assert(sched_step(&s, t0) == 1000);   /* next due 0x2E8 after the wrap */
    assert(j.runs == 1);
    assert(sched_step(&s, 0x100u) == 0x2E8u - 0x100u);
    assert(j.runs == 1);
    sched_step(&s, 0x2E8u);
    assert(j.runs == 2);
}

static void test_lock_balanced(void)
{
    static const hal_lock_t lock = {.lock = lock_fn, .unlock = unlock_fn};
    sched_t s;
    sched_init(&s, &lock);
    job_t j = {.ok = true};
    int id = sched_add(&s, &(sched_spec_t){.run = job_run, .user = &j, .period_ms = 10}, 0);
    assert(sched_trigger(&s, id, 0) && sched_enable(&s, id, true, 0));
    sched_step(&s, 0);
    assert(sched_failures(&s, id) == 0);
    assert(lock_depth == 0);
}

/* A job may call back into the scheduler, because the lock is not held while a job runs. */
static sched_t *reentry_sched;
static int      reentry_target;

static bool reentrant_run(void *user)
{
    (void)user;
    assert(lock_depth == 0);
    return sched_trigger(reentry_sched, reentry_target, 0);
}

static void test_reentrant(void)
{
    static const hal_lock_t lock = {.lock = lock_fn, .unlock = unlock_fn};
    sched_t s;
    sched_init(&s, &lock);
    reentry_sched = &s;
    job_t other = {.ok = true};
    reentry_target = sched_add(&s, &(sched_spec_t){.run = job_run, .user = &other, .period_ms = 100'000, .first_delay_ms = 50'000}, 0);
    assert(sched_add(&s, &(sched_spec_t){.run = reentrant_run, .period_ms = 100'000}, 0) == 1);
    sched_step(&s, 10);   /* runs the second job, which makes the first due */
    assert(other.runs == 0);
    sched_step(&s, 10);
    assert(other.runs == 1);
    assert(lock_depth == 0);
}

static void test_run_loop_and_start(void)
{
    static const hal_clock_t clock = {.now_ms = clk_now, .sleep_ms = clk_sleep};
    static const hal_runner_t runner = {.spawn = runner_spawn};
    sched_t s;
    sched_init(&s, nullptr);
    job_t j = {.ok = true};
    assert(sched_add(&s, &(sched_spec_t){.run = job_run, .user = &j, .period_ms = 250}, 0) == 0);

    assert(!sched_start(&s, nullptr, &runner));
    assert(!sched_start(&s, &clock, nullptr));
    assert(!sched_start(&s, &clock, &(hal_runner_t){}));

    spawn_ok = false;
    assert(!sched_start(&s, &clock, &runner));   /* platform without tasks */
    spawn_ok = true;
    assert(sched_start(&s, &clock, &runner));
    assert(spawned_entry != nullptr && spawned_arg == &s);

    /* Run the task body by hand: it steps and sleeps until stopped. */
    fake_now = 0;
    stop_target = &s;
    stop_after_sleeps = 4;
    spawned_entry(spawned_arg);
    assert(sleeps == 4);
    assert(j.runs == 4);       /* ran at 0, 250, 500, 750 */
    assert(slept_ms == 1000);

    /* A stop requested before the loop starts returns at once. */
    int before = j.runs;
    spawned_entry(spawned_arg);
    assert(j.runs == before && sleeps == 4);

    /* Starting again clears the stop flag. */
    stop_target = nullptr;
    assert(sched_start(&s, &clock, &runner));
    stop_target = &s;
    stop_after_sleeps = sleeps + 1;
    spawned_entry(spawned_arg);
    assert(sleeps == 5);
}

int main(void)
{
    test_backoff();
    test_periodic();
    test_first_delay_and_order();
    test_failure_backoff();
    test_enable_trigger_and_limits();
    test_pause();
    test_wrap();
    test_lock_balanced();
    test_reentrant();
    test_run_loop_and_start();
    printf("test_scheduler: ok\n");
    return 0;
}
