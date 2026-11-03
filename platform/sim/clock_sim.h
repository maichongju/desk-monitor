/* Simulator clock and task runners. The simulator is single threaded apart from one-shot workers: the
 * main loop calls sched_step() itself, so the scheduler's runner never creates a task and there is no lock. */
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

/* spawn() starts a real thread (detached). For work that blocks, such as the city search, so the main loop
 * keeps drawing. The scheduler does not use it: it stays stepped from the main loop. Code run this way
 * must not log (the logger has no lock). */
const hal_runner_t *hal_sim_worker_runner(void);

#ifdef __cplusplus
}
#endif
#endif
