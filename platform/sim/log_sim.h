/* Simulator log sinks: console and file. Both write the standard line layout. */
#ifndef LOG_SIM_H
#define LOG_SIM_H

#include <stdio.h>

#include "hal.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Prints to stdout, flushed per line. */
const hal_log_sink_t *hal_sim_log_console(void);

typedef struct {
    FILE          *fp;
    hal_log_sink_t sink;   /* hand this to logger_add_sink */
} hal_sim_log_file_t;

/* Creates or truncates `path` (one file per run). Returns false when it cannot be opened; the
 * sink is then inert, so callers may ignore the result. */
bool hal_sim_log_file_open(hal_sim_log_file_t *f, const char *path);
void hal_sim_log_file_close(hal_sim_log_file_t *f);

#ifdef __cplusplus
}
#endif
#endif
