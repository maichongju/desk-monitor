#include "base/scheduler.h"

constexpr unsigned FAILURE_CAP = 16;   /* far above the point where the back-off reaches its maximum */

static void take(const sched_t *s)
{
    if (s->lock) {
        s->lock->lock(s->lock->ctx);
    }
}

static void give(const sched_t *s)
{
    if (s->lock) {
        s->lock->unlock(s->lock->ctx);
    }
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

void sched_init(sched_t *s, const hal_lock_t *lock)
{
    *s = (sched_t){.lock = lock};
}

int sched_add(sched_t *s, const sched_spec_t *spec, uint32_t now_ms)
{
    if (spec == nullptr || spec->run == nullptr || spec->period_ms == 0) {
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
    give(s);
    return true;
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
    give(s);
    return true;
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

uint32_t sched_step(sched_t *s, uint32_t now_ms)
{
    /* Pick the due job that has waited longest; copy what we need so the job runs without the lock. */
    int pick = -1;
    sched_run_fn_t run = nullptr;
    void *user = nullptr;
    take(s);
    int32_t worst = -1;
    for (int i = 0; i < SCHED_MAX_JOBS; i++) {
        const sched_job_t *j = &s->jobs[i];
        if (!j->used || !j->enabled || j->paused) {
            continue;
        }
        int32_t late = overdue_by(now_ms, j->next_due_ms);
        if (late >= 0 && late > worst) {
            worst = late;
            pick = i;
        }
    }
    if (pick >= 0) {
        run = s->jobs[pick].spec.run;
        user = s->jobs[pick].spec.user;
    }
    give(s);

    if (pick >= 0) {
        bool ok = run(user);
        take(s);
        sched_job_t *j = &s->jobs[pick];
        if (ok) {
            j->failures = 0;
            j->next_due_ms = now_ms + j->spec.period_ms;
        } else {
            if (j->failures < FAILURE_CAP) {
                j->failures++;
            }
            uint32_t back = sched_backoff_ms(j->failures);
            j->next_due_ms = now_ms + (back > j->spec.period_ms ? back : j->spec.period_ms);
        }
        give(s);
    }

    uint32_t wait = SCHED_IDLE_WAIT_MS;
    take(s);
    for (int i = 0; i < SCHED_MAX_JOBS; i++) {
        const sched_job_t *j = &s->jobs[i];
        if (!j->used || !j->enabled || j->paused) {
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
    return valid_id(s, id) ? s->jobs[id].failures : -1;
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
}

bool sched_start(sched_t *s, const hal_clock_t *clock, const hal_runner_t *runner)
{
    if (clock == nullptr || runner == nullptr || runner->spawn == nullptr) {
        return false;
    }
    s->clock = clock;
    atomic_store(&s->stop, false);
    return runner->spawn(runner->ctx, "sched", task_entry, s);
}

void sched_stop(sched_t *s)
{
    atomic_store(&s->stop, true);
}
