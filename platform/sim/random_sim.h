/* Simulator random numbers: the operating system's secure generator. */
#ifndef RANDOM_SIM_H
#define RANDOM_SIM_H

#include "hal.h"

#ifdef __cplusplus
extern "C" {
#endif

const hal_random_t *hal_sim_random(void);

#ifdef __cplusplus
}
#endif
#endif
