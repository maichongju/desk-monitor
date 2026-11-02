/* Simulator clock and task runner. The simulator is single threaded: the main loop calls
 * sched_step() itself, so the runner never creates a task and there is no lock. */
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

#ifdef __cplusplus
}
#endif
#endif
