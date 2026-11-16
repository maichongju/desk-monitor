/* Simulator clock, locks and task runners. The UI runs on the main thread; the network jobs run on the net manager's
 * worker threads (hal_sim_worker_runner() under sched_start_workers()), so everything they share with the UI has a
 * lock from hal_sim_lock_new(). The scheduler of the cheap local jobs (time, PC link) is still stepped by the main
 * loop through hal_sim_runner(), which never creates a task. */
#ifndef CLOCK_SIM_H
#define CLOCK_SIM_H

#include "hal.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Monotonic clock from the host (milliseconds since the first call). */
const hal_clock_t *hal_sim_clock(void);

/* spawn() always returns false. */
const hal_runner_t *hal_sim_runner(void);

/* spawn() starts a real thread (detached). For work that blocks, such as the city search and the net manager's
 * workers, so the main loop keeps drawing. Code run this way may log once logger_set_lock() has been given a lock. */
const hal_runner_t *hal_sim_worker_runner(void);

/* A new mutex for state shared between threads (store, scheduler, logger, key-value store, a fetch job). Never
 * recursive. nullptr when out of memory. */
const hal_lock_t *hal_sim_lock_new(void);

#ifdef __cplusplus
}
#endif
#endif
