#include "base/scheduler.h"

#include "base/lockutil.h"

constexpr unsigned FAILURE_CAP = 16;   /* far above the point where the back-off reaches its maximum */
constexpr int32_t LATE_CAP_MS = 3600'000;   /* a job is never counted as more overdue than this */

/* The job this thread is running, for sched_cancelled(). */
static thread_local sched_t *cur_sched;
static thread_local int cur_id = -1;

static void take(const sched_t *s)
{
    lock_take(s->lock);
}

static void give(const sched_t *s)
{
    lock_give(s->lock);
}

static bool valid_id(const sched_t *s, int id)
{
    return id >= 0 && id < SCHED_MAX_JOBS && s->jobs[id].used;
}

/* Signed distance of `due` from `now`: negative while still in the future. Wrap-safe. */
static int32_t overdue_by(uint32_t now_ms, uint32_t due_ms)
{
    return (int32_t)(now_ms - due_ms);
}

static uint32_t max_u32(uint32_t a, uint32_t b)
{
    return a > b ? a : b;
}

static bool runnable(const sched_job_t *j)
{
    return j->used && j->enabled && !j->paused && !j->running;
}

void sched_init(sched_t *s, const hal_lock_t *lock)
{
    *s = (sched_t){.lock = lock};
}

int sched_add(sched_t *s, const sched_spec_t *spec, uint32_t now_ms)
{
    if (spec == nullptr || (spec->run == nullptr && spec->run_net == nullptr) || spec->period_ms == 0) {
        return -1;
    }
    int id = -1;
    take(s);
    for (int i = 0; i < SCHED_MAX_JOBS; i++) {
        if (!s->jobs[i].used) {
            s->jobs[i] = (sched_job_t){
                .spec = *spec,
                .next_due_ms = now_ms + spec->first_delay_ms,
                .used = true,
                .enabled = true,
            };
            if (s->jobs[i].spec.name == nullptr) {
                s->jobs[i].spec.name = "job";
            }
            s->count++;
            id = i;
            break;
        }
    }
    give(s);
    return id;
}

bool sched_trigger(sched_t *s, int id, uint32_t now_ms)
{
    if (!valid_id(s, id)) {
        return false;
    }
    take(s);
    s->jobs[id].next_due_ms = now_ms;
    if (s->jobs[id].running) {
        s->jobs[id].kick = true;   /* the run in progress may have read the old settings */
    }
    give(s);
    return true;
}

uint32_t sched_runs(const sched_t *s, int id)
{
    if (!valid_id(s, id)) {
        return 0;
    }
    take(s);
    uint32_t n = s->jobs[id].runs;
    give(s);
    return n;
}

uint32_t sched_trigger_run(sched_t *s, int id, uint32_t now_ms)
{
    if (!valid_id(s, id)) {
        return 0;
    }
    take(s);
    sched_job_t *j = &s->jobs[id];
    j->next_due_ms = now_ms;
    uint32_t done = j->runs + 1;
    if (j->running) {
        j->kick = true;
        done++;   /* the run in progress is not the one asked for */
    }
    give(s);
    return done;
}

bool sched_backing_off(const sched_t *s, int id, uint32_t now_ms)
{
    if (!valid_id(s, id)) {
        return false;
    }
    take(s);
    const sched_job_t *j = &s->jobs[id];
    bool waiting = j->failures > 0 && (j->running || overdue_by(now_ms, j->next_due_ms) < 0);
    give(s);
    return waiting;
}

bool sched_enable(sched_t *s, int id, bool enabled, uint32_t now_ms)
{
    if (!valid_id(s, id)) {
        return false;
    }
    take(s);
    sched_job_t *j = &s->jobs[id];
    if (enabled && !j->enabled) {
        j->failures = 0;
        j->next_due_ms = now_ms;
    }
    j->enabled = enabled;
    if (!enabled && j->running) {
        j->cancel = true;
    }
    give(s);
    return true;
}

bool sched_pause(sched_t *s, int id, bool paused)
{
    if (!valid_id(s, id)) {
        return false;
    }
    take(s);
    s->jobs[id].paused = paused;
    s->jobs[id].cancel = paused && s->jobs[id].running;   /* resuming takes the request back: it may carry on */
    give(s);
    return true;
}

bool sched_cancelled(void *unused)
{
    (void)unused;
    sched_t *s = cur_sched;
    if (s == nullptr) {
        return false;
    }
    take(s);
    bool stop = s->jobs[cur_id].cancel;
    give(s);
    return stop || atomic_load(&s->stop);
}

bool sched_set_priority(sched_t *s, int id, sched_prio_t priority)
{
    if (!valid_id(s, id)) {
        return false;
    }
    take(s);
    s->jobs[id].spec.priority = priority;
    give(s);
    return true;
}

bool sched_is_enabled(const sched_t *s, int id)
{
    if (!valid_id(s, id)) {
        return false;
    }
    take(s);
    bool on = s->jobs[id].enabled;
    give(s);
    return on;
}

uint32_t sched_backoff_ms(unsigned failures)
{
    if (failures == 0) {
        return 0;
    }
    unsigned shift = failures - 1 < FAILURE_CAP ? failures - 1 : FAILURE_CAP;
    uint64_t ms = (uint64_t)SCHED_BACKOFF_MIN_MS << shift;
    return ms > SCHED_BACKOFF_MAX_MS ? SCHED_BACKOFF_MAX_MS : (uint32_t)ms;
}

static void count_failure(sched_job_t *j)
{
    if (j->failures < FAILURE_CAP) {
        j->failures++;
    }
}

/* What a finished run means for the timer. The lock is held. */
static void settle(sched_job_t *j, net_result_t res, uint32_t now_ms)
{
    uint32_t period = j->spec.period_ms;
    uint32_t delay = period;
    switch (res.status) {
    case NET_OK:
    case NET_NOT_FOUND:      /* the service answered: nothing to retry */
        j->failures = 0;
        break;
    case NET_NO_CONNECTION:  /* waiting for the network is not the job's fault: look again soon, without climbing */
        delay = max_u32(period, SCHED_OFFLINE_RETRY_MS);
        break;
    case NET_CANCELLED:      /* its settings changed under it: again at once, with the new ones */
        delay = 0;
        break;
    case NET_RATE_LIMITED:   /* leave the service alone for as long as it asked, at least the usual back-off */
        count_failure(j);
        delay = max_u32(max_u32(period, sched_backoff_ms(j->failures)), res.retry_after_ms);
        break;
    case NET_TIMEOUT:
    case NET_SERVER_ERROR:
    case NET_BAD_REPLY:
    case NET_ERROR_OTHER:
    case NET_STATUS_COUNT:
        count_failure(j);
        delay = max_u32(period, sched_backoff_ms(j->failures));
        break;
    }
    j->next_due_ms = now_ms + delay;
}

uint32_t sched_step(sched_t *s, uint32_t now_ms)
{
    /* Pick the due job with the highest priority, and among those the one that has waited longest; mark it running
     * and copy what we need so the job runs without the lock. */
    int pick = -1;
    sched_run_fn_t run = nullptr;
    sched_net_fn_t run_net = nullptr;
    void *user = nullptr;
    take(s);
    int32_t worst = -1;
    int prio = 0;
    for (int i = 0; i < SCHED_MAX_JOBS; i++) {
        sched_job_t *j = &s->jobs[i];
        /* A job that waits long past its time (paused, or never picked) has its due time moved along, or after
         * about 25 days the signed distance would read it as still to come. */
        if (j->used && overdue_by(now_ms, j->next_due_ms) > LATE_CAP_MS) {
            j->next_due_ms = now_ms - (uint32_t)LATE_CAP_MS;
        }
        if (!runnable(j)) {
            continue;
        }
        int32_t late = overdue_by(now_ms, j->next_due_ms);
        if (late < 0) {
            continue;
        }
        int p = (int)j->spec.priority;
        if (pick < 0 || p > prio || (p == prio && late > worst)) {
            pick = i;
            prio = p;
            worst = late;
        }
    }
    if (pick >= 0) {
        s->jobs[pick].running = true;
        s->jobs[pick].kick = false;
        s->jobs[pick].cancel = false;
        run = s->jobs[pick].spec.run;
        run_net = s->jobs[pick].spec.run_net;
        user = s->jobs[pick].spec.user;
    }
    give(s);

    if (pick >= 0) {
        cur_sched = s;
        cur_id = pick;
        net_result_t res = run_net != nullptr ? run_net(user)
                                              : net_result(run(user) ? NET_OK : NET_ERROR_OTHER);
        cur_sched = nullptr;
        cur_id = -1;
        if (s->clock != nullptr && res.took_ms == 0) {
            res.took_ms = s->clock->now_ms(s->clock->ctx) - now_ms;
        }
        take(s);
        sched_job_t *j = &s->jobs[pick];
        settle(j, res, now_ms);
        if (j->kick) {
            j->next_due_ms = now_ms;
            j->kick = false;
        }
        j->last = res;
        j->runs++;
        j->running = false;
        j->cancel = false;
        give(s);
    }

    uint32_t idle = s->idle_wait_ms != 0 ? s->idle_wait_ms : SCHED_IDLE_WAIT_MS;
    uint32_t wait = idle;
    take(s);
    for (int i = 0; i < SCHED_MAX_JOBS; i++) {
        const sched_job_t *j = &s->jobs[i];
        if (!runnable(j)) {   /* one another worker is in is not waiting for us */
            continue;
        }
        int32_t late = overdue_by(now_ms, j->next_due_ms);
        uint32_t left = late >= 0 ? 0 : (uint32_t)-(int64_t)late;
        if (left < wait) {
            wait = left;
        }
    }
    give(s);
    return wait;
}

int sched_failures(const sched_t *s, int id)
{
    if (!valid_id(s, id)) {
        return -1;
    }
    take(s);
    int n = s->jobs[id].failures;
    give(s);
    return n;
}

bool sched_last(const sched_t *s, int id, net_result_t *out)
{
    if (!valid_id(s, id)) {
        return false;
    }
    take(s);
    *out = s->jobs[id].last;
    give(s);
    return true;
}

void sched_run(sched_t *s, const hal_clock_t *clock)
{
    s->clock = clock;
    while (!atomic_load(&s->stop)) {
        uint32_t wait = sched_step(s, clock->now_ms(clock->ctx));
        if (wait > 0 && !atomic_load(&s->stop)) {
            clock->sleep_ms(clock->ctx, wait);
        }
    }
}

static void task_entry(void *arg)
{
    sched_t *s = arg;
    sched_run(s, s->clock);
    atomic_fetch_sub(&s->active, 1);
}

int sched_start_workers(sched_t *s, const hal_clock_t *clock, const hal_runner_t *runner, int workers)
{
    if (clock == nullptr || runner == nullptr || runner->spawn == nullptr || workers < 1) {
        return 0;
    }
    if (workers > SCHED_MAX_WORKERS) {
        workers = SCHED_MAX_WORKERS;
    }
    s->clock = clock;
    atomic_store(&s->stop, false);
    int started = 0;
    for (int i = 0; i < workers; i++) {
        atomic_fetch_add(&s->active, 1);
        if (!runner->spawn(runner->ctx, "sched", task_entry, s)) {
            atomic_fetch_sub(&s->active, 1);
            break;
        }
        started++;
    }
    return started;
}

bool sched_start(sched_t *s, const hal_clock_t *clock, const hal_runner_t *runner)
{
    return sched_start_workers(s, clock, runner, 1) == 1;
}

void sched_stop(sched_t *s)
{
    atomic_store(&s->stop, true);
}
