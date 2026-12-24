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
static int           spawn_count;
static int           spawn_fail_after = -1;   /* spawn number (from 0) that fails; -1 = none */

static bool runner_spawn(void *ctx, const char *name, hal_task_fn_t entry, void *arg)
{
    (void)ctx;
    assert(strcmp(name, "sched") == 0);
    spawned_entry = entry;
    spawned_arg = arg;
    if (spawn_fail_after >= 0 && spawn_count++ == spawn_fail_after) {
        return false;
    }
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

/* What a refresh by hand asks: has the run it wished for finished, and may it wish for one? */
static void test_trigger_run(void)
{
    sched_t s;
    sched_init(&s, nullptr);
    job_t j = {.ok = true};
    int id = sched_add(&s, &(sched_spec_t){.run = job_run, .user = &j, .period_ms = 600'000}, 0);
    sched_step(&s, 0);
    assert(sched_runs(&s, id) == 1 && !sched_backing_off(&s, id, 1000));
    uint32_t done = sched_trigger_run(&s, id, 1000);
    assert(done == 2 && sched_runs(&s, id) < done);
    sched_step(&s, 1000);
    assert(sched_runs(&s, id) == done);

    j.ok = false;
    sched_trigger(&s, id, 2000);
    sched_step(&s, 2000);
    assert(sched_backing_off(&s, id, 3000));                     /* waiting it out */
    assert(!sched_backing_off(&s, id, 2000 + 600'000));          /* due again */
    assert(sched_runs(&s, 7) == 0 && sched_trigger_run(&s, 7, 0) == 0 && !sched_backing_off(&s, -1, 0));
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


/* ---- the net manager: priority, one run per job, status back-off, workers ---- */

static int order[8];
static int order_n;

static bool log_a(void *u) { (void)u; order[order_n++] = 'a'; return true; }
static bool log_b(void *u) { (void)u; order[order_n++] = 'b'; return true; }
static bool log_c(void *u) { (void)u; order[order_n++] = 'c'; return true; }

static void test_priority(void)
{
    sched_t s;
    sched_init(&s, nullptr);
    order_n = 0;
    /* a is the one that waited longest, but c outranks it, and b (urgent) outranks both */
    assert(sched_add(&s, &(sched_spec_t){.run = log_a, .period_ms = 1000, .priority = SCHED_PRIO_LOW}, 0) == 0);
    assert(sched_add(&s, &(sched_spec_t){.run = log_c, .period_ms = 1000, .first_delay_ms = 100, .priority = SCHED_PRIO_HIGH}, 0) == 1);
    assert(sched_add(&s, &(sched_spec_t){.run = log_b, .period_ms = 1000, .first_delay_ms = 200, .priority = SCHED_PRIO_URGENT}, 0) == 2);
    sched_step(&s, 500);
    sched_step(&s, 500);
    sched_step(&s, 500);
    assert(order_n == 3 && order[0] == 'b' && order[1] == 'c' && order[2] == 'a');

    /* the same priority: the one that waited longest, as before */
    sched_t t;
    sched_init(&t, nullptr);
    order_n = 0;
    assert(sched_add(&t, &(sched_spec_t){.run = log_a, .period_ms = 1000, .first_delay_ms = 300}, 0) == 0);
    assert(sched_add(&t, &(sched_spec_t){.run = log_b, .period_ms = 1000, .first_delay_ms = 100}, 0) == 1);
    sched_step(&t, 400);
    sched_step(&t, 400);
    assert(order_n == 2 && order[0] == 'b' && order[1] == 'a');
}

/* While a job runs, another worker stepping the scheduler must leave it alone and take the next one. */
static sched_t *busy_sched;
static int      busy_runs, other_runs;
static uint32_t busy_wait;

static bool busy_run(void *u)
{
    (void)u;
    busy_runs++;
    busy_wait = sched_step(busy_sched, 1000);   /* a second worker, while this run is in progress */
    return true;
}

static bool other_run(void *u)
{
    (void)u;
    other_runs++;
    return true;
}

static void test_one_run_per_job(void)
{
    sched_t s;
    sched_init(&s, nullptr);
    busy_sched = &s;
    busy_runs = other_runs = 0;
    assert(sched_add(&s, &(sched_spec_t){.run = busy_run, .period_ms = 5000, .priority = SCHED_PRIO_HIGH}, 1000) == 0);
    assert(sched_add(&s, &(sched_spec_t){.run = other_run, .period_ms = 5000}, 1000) == 1);
    sched_step(&s, 1000);
    assert(busy_runs == 1);      /* never entered twice */
    assert(other_runs == 1);     /* the second worker took the other job */
    assert(busy_wait == SCHED_IDLE_WAIT_MS);   /* and did not count the running job as due */
    sched_step(&s, 1001);
    assert(busy_runs == 1 && other_runs == 1);
}

/* A job triggered while it runs (its settings changed under it) runs again as soon as it ends. */
static sched_t *kick_sched;
static int      kick_id, kick_runs;

static bool kick_run(void *u)
{
    (void)u;
    if (kick_runs++ == 0) {
        assert(sched_trigger(kick_sched, kick_id, 0));
    }
    return true;
}

static void test_trigger_while_running(void)
{
    sched_t s;
    sched_init(&s, nullptr);
    kick_sched = &s;
    kick_runs = 0;
    kick_id = sched_add(&s, &(sched_spec_t){.run = kick_run, .period_ms = 60'000}, 100);
    sched_step(&s, 100);
    assert(kick_runs == 1);
    sched_step(&s, 101);   /* due again at once, not a period later */
    assert(kick_runs == 2);
    sched_step(&s, 102);
    assert(kick_runs == 2);
}

static net_result_t scripted;
static int          scripted_runs;

static net_result_t scripted_run(void *u)
{
    (void)u;
    scripted_runs++;
    return scripted;
}

/* What each status does to the timer, failure count and last result. */
static void test_status_backoff(void)
{
    sched_t s;
    sched_init(&s, nullptr);
    int id = sched_add(&s, &(sched_spec_t){.run_net = scripted_run, .period_ms = 5000}, 0);
    uint32_t now = 0;
    net_result_t last;

    /* success and "not found": a normal period, failures cleared */
    scripted = net_result(NET_TIMEOUT);
    sched_step(&s, now);
    assert(sched_failures(&s, id) == 1);
    now = 30'000;
    scripted = net_result(NET_NOT_FOUND);
    sched_step(&s, now);
    assert(sched_failures(&s, id) == 0 && s.jobs[id].next_due_ms == now + 5000);

    /* no connection: looks again after SCHED_OFFLINE_RETRY_MS (the period is shorter), failures never climb */
    now += 5000;
    scripted = net_result(NET_NO_CONNECTION);
    for (int i = 0; i < 4; i++) {
        sched_step(&s, now);
        assert(sched_failures(&s, id) == 0);
        assert(s.jobs[id].next_due_ms == now + SCHED_OFFLINE_RETRY_MS);
        now += SCHED_OFFLINE_RETRY_MS;
    }
    assert(sched_last(&s, id, &last) && last.status == NET_NO_CONNECTION);

    /* rate limited: at least what the server asked, and at least the back-off */
    scripted = (net_result_t){.status = NET_RATE_LIMITED, .retry_after_ms = 120'000};
    sched_step(&s, now);
    assert(sched_failures(&s, id) == 1 && s.jobs[id].next_due_ms == now + 120'000);
    now += 120'000;
    scripted = (net_result_t){.status = NET_RATE_LIMITED, .retry_after_ms = 1000};
    sched_step(&s, now);
    assert(sched_failures(&s, id) == 2 && s.jobs[id].next_due_ms == now + 60'000);   /* the back-off is longer */
    now += 60'000;

    /* every other failure backs off by count; the catch-all is one of them and is never a success */
    net_status_t failing[] = {NET_TIMEOUT, NET_SERVER_ERROR, NET_BAD_REPLY, NET_ERROR_OTHER};
    for (size_t i = 0; i < sizeof failing / sizeof failing[0]; i++) {
        scripted = (net_result_t){.status = failing[i], .platform_code = 77};
        int before = sched_failures(&s, id);
        sched_step(&s, now);
        assert(sched_failures(&s, id) == before + 1);
        assert(s.jobs[id].next_due_ms == now + sched_backoff_ms((unsigned)before + 1));
        assert(sched_last(&s, id, &last) && last.status == failing[i]);
        now = s.jobs[id].next_due_ms;
    }
    assert(last.platform_code == 77);

    /* cancelled: nothing failed, it runs again at once */
    scripted = net_result(NET_CANCELLED);
    int fails = sched_failures(&s, id);
    int runs = scripted_runs;
    sched_step(&s, now);
    assert(sched_failures(&s, id) == fails && scripted_runs == runs + 1);
    scripted = net_result(NET_OK);
    sched_step(&s, now);
    assert(scripted_runs == runs + 2 && sched_failures(&s, id) == 0);

    /* a legacy bool job that fails counts as the catch-all */
    sched_t t;
    sched_init(&t, nullptr);
    job_t bad = {.ok = false};
    int bid = sched_add(&t, &(sched_spec_t){.run = job_run, .user = &bad, .period_ms = 1000}, 0);
    sched_step(&t, 0);
    assert(sched_last(&t, bid, &last) && last.status == NET_ERROR_OTHER && !sched_last(&t, 9, &last));
}

static void test_workers(void)
{
    static const hal_clock_t clock = {.now_ms = clk_now, .sleep_ms = clk_sleep};
    static const hal_runner_t runner = {.spawn = runner_spawn};
    sched_t s;
    sched_init(&s, nullptr);

    spawn_ok = true;
    spawn_count = 0;
    spawn_fail_after = -1;
    assert(sched_start_workers(&s, &clock, &runner, 3) == 3);
    assert(atomic_load(&s.active) == 3);
    assert(sched_start_workers(&s, &clock, &runner, 99) == SCHED_MAX_WORKERS);   /* clamped */
    assert(sched_start_workers(&s, &clock, &runner, 0) == 0);
    assert(sched_start_workers(&s, nullptr, &runner, 2) == 0 && sched_start_workers(&s, &clock, nullptr, 2) == 0);

    /* the platform runs out of tasks after the second: that many started, none counted for the third */
    sched_t t;
    sched_init(&t, nullptr);
    spawn_count = 0;
    spawn_fail_after = 2;
    assert(sched_start_workers(&t, &clock, &runner, 4) == 2);
    assert(atomic_load(&t.active) == 2);
    spawn_fail_after = -1;

    /* a worker that is told to stop leaves the count */
    sched_t u;
    sched_init(&u, nullptr);
    assert(sched_start_workers(&u, &clock, &runner, 1) == 1 && atomic_load(&u.active) == 1);
    sched_stop(&u);
    spawned_entry(spawned_arg);
    assert(atomic_load(&u.active) == 0);

    /* a worker sleeps at most idle_wait_ms when asked to be quick */
    sched_t v;
    sched_init(&v, nullptr);
    v.idle_wait_ms = 100;
    assert(sched_step(&v, 0) == 100);
}

/* ---- cancelling a request in flight ---- */

typedef struct {
    sched_t *s;
    int      id;
    int      action;      /* what the "UI" does while the job is running: 0 nothing, 1 pause, 2 pause then resume, 3 disable, 4 stop */
    bool     saw_cancel;
    bool     before;      /* the answer outside of any job, after the run */
} cancel_job_t;

static net_result_t cancel_run(void *user)
{
    cancel_job_t *c = user;
    switch (c->action) {
    case 1: assert(sched_pause(c->s, c->id, true)); break;
    case 2: assert(sched_pause(c->s, c->id, true)); assert(sched_pause(c->s, c->id, false)); break;
    case 3: assert(sched_enable(c->s, c->id, false, fake_now)); break;
    case 4: sched_stop(c->s); break;
    default: break;
    }
    c->saw_cancel = sched_cancelled(nullptr);   /* what the HAL's cancel poll would see */
    return c->saw_cancel ? net_result(NET_CANCELLED) : net_result(NET_OK);
}

static void test_cancel(void)
{
    assert(!sched_cancelled(nullptr));   /* outside a job: nothing to cancel */
    const int expect[5] = {false, true, false, true, true};
    for (int action = 0; action < 5; action++) {
        sched_t s;
        sched_init(&s, nullptr);
        cancel_job_t c = {.s = &s, .action = action};
        c.id = sched_add(&s, &(sched_spec_t){.name = "c", .run_net = cancel_run, .user = &c, .period_ms = 1000}, 0);
        fake_now = 0;
        (void)sched_step(&s, 0);
        assert(c.saw_cancel == (bool)expect[action]);
        assert(!sched_cancelled(nullptr));   /* the flag does not leak out of the run */
        net_result_t last;
        assert(sched_last(&s, c.id, &last));
        assert(last.status == (expect[action] ? NET_CANCELLED : NET_OK));
    }

    /* a paused job that was cancelled does not rerun until resumed; then it goes again at once */
    sched_t s;
    sched_init(&s, nullptr);
    cancel_job_t c = {.s = &s, .action = 1};
    c.id = sched_add(&s, &(sched_spec_t){.name = "c", .run_net = cancel_run, .user = &c, .period_ms = 1000}, 0);
    (void)sched_step(&s, 0);
    (void)sched_step(&s, 10);
    assert(s.jobs[c.id].runs == 1);
    c.action = 0;
    assert(sched_pause(&s, c.id, false));
    (void)sched_step(&s, 10);
    assert(s.jobs[c.id].runs == 2 && !c.saw_cancel);
}

/* A job left paused for weeks is far past due, further than a signed 32-bit distance holds. */
static void test_paused_for_weeks(void)
{
    constexpr uint32_t DAY = 86'400'000;
    for (int days = 1; days <= 60; days++) {
        sched_t s;
        sched_init(&s, nullptr);
        job_t due = {.ok = true}, later = {.ok = true};
        uint32_t now = 0xFFF00000u;
        int a = sched_add(&s, &(sched_spec_t){.name = "due", .run = job_run, .user = &due, .period_ms = 1'000}, now);
        int b = sched_add(&s, &(sched_spec_t){.name = "later", .run = job_run, .user = &later, .period_ms = 1'000,
                                              .first_delay_ms = 20 * DAY}, now);
        assert(sched_pause(&s, a, true) && sched_pause(&s, b, true));
        for (int d = 0; d < days; d++) {   /* the workers keep stepping */
            now += DAY;
            sched_step(&s, now);
        }
        assert(due.runs == 0 && later.runs == 0);
        assert(sched_pause(&s, a, false) && sched_pause(&s, b, false));
        sched_step(&s, now);
        sched_step(&s, now);
        assert(due.runs == 1);
        assert(later.runs == (days >= 20 ? 1 : 0));
    }
}

int main(void)
{
    test_paused_for_weeks();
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
    test_priority();
    test_one_run_per_job();
    test_trigger_while_running();
    test_status_backoff();
    test_workers();
    test_cancel();
    test_trigger_run();
    printf("test_scheduler: ok\n");
    return 0;
}
