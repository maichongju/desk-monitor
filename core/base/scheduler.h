/* Scheduler: runs periodic jobs (providers) one at a time, with exponential back-off after a failed
 * run. The timing rules live here and are tested on the PC; where the loop runs and how it sleeps
 * comes from the HAL (hal_clock_t, hal_runner_t, hal_lock_t). Pure C, no platform headers except
 * hal.h. */
#ifndef SCHEDULER_H
#define SCHEDULER_H

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

#include "hal.h"

#ifdef __cplusplus
extern "C" {
#endif

constexpr int      SCHED_MAX_JOBS = 8;
constexpr uint32_t SCHED_BACKOFF_MIN_MS = 30'000;    /* delay after the first failure, doubling */
constexpr uint32_t SCHED_BACKOFF_MAX_MS = 900'000;   /* 15 minutes */
constexpr uint32_t SCHED_IDLE_WAIT_MS = 1'000;       /* longest sleep, so stop and new jobs are noticed */

/* One run of a job. Returns true on success. Must not block for long and must not sleep: the
 * scheduler owns timing. */
typedef bool (*sched_run_fn_t)(void *user);

typedef struct {
    const char    *name;           /* for logs */
    sched_run_fn_t run;
    void          *user;
    uint32_t       period_ms;      /* time between successful runs; must be > 0 */
    uint32_t       first_delay_ms; /* 0 = due at once */
} sched_spec_t;

typedef struct {
    sched_spec_t spec;
    uint32_t     next_due_ms;
    uint8_t      failures;     /* consecutive failed runs, saturating */
    bool         used;
    bool         enabled;
    bool         paused;       /* nothing on screen needs it: skipped like a disabled job, but its timer is kept */
} sched_job_t;

typedef struct {
    sched_job_t        jobs[SCHED_MAX_JOBS];
    int                count;
    const hal_lock_t  *lock;       /* nullptr when only one task touches the scheduler */
    const hal_clock_t *clock;      /* set by sched_start() / sched_run() */
    atomic_bool        stop;
} sched_t;

void sched_init(sched_t *s, const hal_lock_t *lock);

/* Registers a job and returns its id, or -1 when the table is full or the spec is invalid. */
[[nodiscard]] int sched_add(sched_t *s, const sched_spec_t *spec, uint32_t now_ms);

/* Make a job due now (a setting changed, Wi-Fi came back). Keeps its failure count, so a job that
 * keeps failing is still backed off after this one run. */
bool sched_trigger(sched_t *s, int id, uint32_t now_ms);

/* A disabled job never runs. Enabling makes it due now and clears its failure count. */
bool sched_enable(sched_t *s, int id, bool enabled, uint32_t now_ms);

/* A paused job does not run, but keeps its due time and failure count (unlike disabling). Resuming it
 * runs it at once only if it came due meanwhile, so showing a page costs one fetch when the data is stale
 * and none when it is fresh. Independent of sched_enable(). */
bool sched_pause(sched_t *s, int id, bool paused);

/* Runs at most one due job (the one waiting longest), then returns how many ms until the next job is
 * due: 0 when another is due already, at most SCHED_IDLE_WAIT_MS otherwise. Wrap-safe. */
uint32_t sched_step(sched_t *s, uint32_t now_ms);

/* Consecutive failures of a job, or -1 for an unknown id. */
int sched_failures(const sched_t *s, int id);

/* Back-off delay after `failures` consecutive failures (1 = first failure). */
uint32_t sched_backoff_ms(unsigned failures);

/* Blocking loop for a dedicated task: step, then sleep, until sched_stop(). Returns at once if
 * sched_stop() was called before it started. */
void sched_run(sched_t *s, const hal_clock_t *clock);

/* Starts that loop as a task through the platform. False when the platform cannot create tasks, in
 * which case the caller calls sched_step() from its own loop (the simulator does). */
[[nodiscard]] bool sched_start(sched_t *s, const hal_clock_t *clock, const hal_runner_t *runner);

/* Asks the loop to return; safe from any task. */
void sched_stop(sched_t *s);

#ifdef __cplusplus
}
#endif
#endif
