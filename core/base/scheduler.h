/* Scheduler, also the net manager: runs periodic jobs (providers) by priority, one run at a time per job, with
 * back-off by the status a run returns. The timing rules live here and are tested on the PC; where the loop runs
 * and how it sleeps comes from the HAL (hal_clock_t, hal_runner_t, hal_lock_t). Pure C, no platform headers
 * except hal.h.
 *
 * Two ways to drive it. One task (or the UI loop) calls sched_step() itself; or sched_start_workers() starts N
 * tasks that each step and sleep, so jobs run side by side and a slow request never holds up the others or the UI.
 * With more than one task the scheduler needs a lock (sched_init), and so does everything a job shares with the UI. */
#ifndef SCHEDULER_H
#define SCHEDULER_H

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

#include "hal.h"
#include "base/net_status.h"

#ifdef __cplusplus
extern "C" {
#endif

constexpr int      SCHED_MAX_JOBS = 12;
constexpr uint32_t SCHED_BACKOFF_MIN_MS = 30'000;    /* delay after the first failure, doubling */
constexpr uint32_t SCHED_BACKOFF_MAX_MS = 900'000;   /* 15 minutes */
constexpr uint32_t SCHED_IDLE_WAIT_MS = 1'000;       /* longest sleep, so stop and new jobs are noticed */
constexpr uint32_t SCHED_OFFLINE_RETRY_MS = 10'000;  /* a job without a connection looks again this often, no back-off */
constexpr int      SCHED_MAX_WORKERS = 4;

/* Which due job a free worker takes first. Equal priorities: the one waiting longest. */
typedef enum : int8_t {
    SCHED_PRIO_LOW = -1,       /* details that only decorate: flight routes and types, the plate picture */
    SCHED_PRIO_NORMAL = 0,     /* background data: the cards of Home, the location lookup */
    SCHED_PRIO_HIGH = 1,       /* data of the page on screen */
    SCHED_PRIO_URGENT = 2      /* something the user is waiting for */
} sched_prio_t;

/* One run of a job. Must not sleep: the scheduler owns timing. A network job may block in its HTTP calls, but only
 * for the timeout of the request: it runs on a worker, never on the UI task. */
typedef bool (*sched_run_fn_t)(void *user);          /* true on success; a failed run backs off like NET_ERROR_OTHER */
typedef net_result_t (*sched_net_fn_t)(void *user);  /* the status says what happened and how to back off */

typedef struct {
    const char    *name;           /* for logs */
    sched_run_fn_t run;            /* exactly one of run and run_net */
    sched_net_fn_t run_net;
    void          *user;
    uint32_t       period_ms;      /* time between successful runs; must be > 0 */
    uint32_t       first_delay_ms; /* 0 = due at once */
    sched_prio_t   priority;       /* SCHED_PRIO_NORMAL when left out */
} sched_spec_t;

typedef struct {
    sched_spec_t spec;
    uint32_t     next_due_ms;
    uint8_t      failures;     /* consecutive failed runs, saturating */
    bool         used;
    bool         enabled;
    bool         paused;       /* nothing on screen needs it: skipped like a disabled job, but its timer is kept */
    bool         running;      /* a worker is in its run function: no other worker takes it */
    bool         kick;         /* triggered while running: due again at once when the run ends */
    bool         cancel;       /* paused or disabled while running: the run is asked to stop (sched_cancelled) */
    net_result_t last;         /* the status of the last finished run; NET_OK before the first */
    uint32_t     runs;         /* finished runs, for tests and the developer readout */
} sched_job_t;

typedef struct {
    sched_job_t        jobs[SCHED_MAX_JOBS];
    int                count;
    const hal_lock_t  *lock;       /* nullptr when only one task touches the scheduler */
    const hal_clock_t *clock;      /* set by sched_start() / sched_run() */
    uint32_t           idle_wait_ms;   /* longest sleep of a worker; 0 = SCHED_IDLE_WAIT_MS */
    atomic_int         active;     /* workers still in their loop */
    atomic_bool        stop;
} sched_t;

void sched_init(sched_t *s, const hal_lock_t *lock);

/* Registers a job and returns its id, or -1 when the table is full or the spec is invalid. */
[[nodiscard]] int sched_add(sched_t *s, const sched_spec_t *spec, uint32_t now_ms);

/* Make a job due now (a setting changed, Wi-Fi came back). Keeps its failure count, so a job that
 * keeps failing is still backed off after this one run. A job that is running is run again as soon as it ends. */
bool sched_trigger(sched_t *s, int id, uint32_t now_ms);

/* Finished runs of a job (0 for an unknown id). */
uint32_t sched_runs(const sched_t *s, int id);

/* As sched_trigger(), and the number sched_runs() reaches when the run asked for here has finished; 0 for an unknown id. */
uint32_t sched_trigger_run(sched_t *s, int id, uint32_t now_ms);

/* True while a job that failed waits out its back-off (or runs after failures): a wish for fresh data should not
 * trigger it. */
bool sched_backing_off(const sched_t *s, int id, uint32_t now_ms);

/* A disabled job never runs. Enabling makes it due now and clears its failure count. */
bool sched_enable(sched_t *s, int id, bool enabled, uint32_t now_ms);

/* A paused job does not run, but keeps its due time and failure count (unlike disabling). Pausing a job that is running
 * asks its request to stop (see sched_cancelled); resuming it before the request noticed lets the request finish. Resuming it
 * runs it at once only if it came due meanwhile, so showing a page costs one fetch when the data is stale
 * and none when it is fresh. Independent of sched_enable(). */
bool sched_pause(sched_t *s, int id, bool paused);

/* True while the job running on this thread has been paused or disabled, or the scheduler is stopping: nobody wants its
 * answer any more. Pass it as hal_http_req_t.cancelled so a request in flight is dropped (HAL_HTTP_ERR_CANCELLED, which a
 * fetcher returns as NET_CANCELLED) and the worker is free at once. False outside a job. Takes the scheduler's lock, so
 * call it only from the HAL's cancel poll, never while holding a lock a job's setters need. */
bool sched_cancelled(void *unused);

/* Changes which jobs go first, for a job whose importance depends on what is on screen. Takes effect at the next pick. */
bool sched_set_priority(sched_t *s, int id, sched_prio_t priority);

/* Whether the job is enabled (false for an unknown id). */
bool sched_is_enabled(const sched_t *s, int id);

/* Runs at most one due job (the highest priority, then the one waiting longest), then returns how many ms until
 * the next job is due: 0 when another is due already, at most the idle wait otherwise. Jobs another worker is
 * running are left alone. Wrap-safe, as long as it is called more often than every 24 days: a job that came due
 * while paused stays due however long the pause. */
uint32_t sched_step(sched_t *s, uint32_t now_ms);

/* Consecutive failures of a job, or -1 for an unknown id. */
int sched_failures(const sched_t *s, int id);

/* The status of the last finished run of a job. False for an unknown id. */
bool sched_last(const sched_t *s, int id, net_result_t *out);

/* Back-off delay after `failures` consecutive failures (1 = first failure). */
uint32_t sched_backoff_ms(unsigned failures);

/* Blocking loop for a dedicated task: step, then sleep, until sched_stop(). Returns at once if
 * sched_stop() was called before it started. */
void sched_run(sched_t *s, const hal_clock_t *clock);

/* Starts that loop as a task through the platform. False when the platform cannot create tasks, in
 * which case the caller calls sched_step() from its own loop. */
[[nodiscard]] bool sched_start(sched_t *s, const hal_clock_t *clock, const hal_runner_t *runner);

/* Starts `workers` (1 to SCHED_MAX_WORKERS) such tasks that share the jobs. Needs a lock from sched_init() when
 * there is more than one. Returns how many started; 0 means none could (the caller then steps it itself). */
[[nodiscard]] int sched_start_workers(sched_t *s, const hal_clock_t *clock, const hal_runner_t *runner, int workers);

/* Asks the loops to return; safe from any task. Requests in progress are asked to stop (sched_cancelled), so workers
 * come back within about a second instead of at the end of a slow request. */
void sched_stop(sched_t *s);

#ifdef __cplusplus
}
#endif
#endif
