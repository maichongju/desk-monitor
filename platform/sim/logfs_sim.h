/* The saved log's folder on a PC, in place of the board's memory card (hal_logfs_t). */
#ifndef LOGFS_SIM_H
#define LOGFS_SIM_H

#include "hal.h"

/* `dir` must stay valid; it is made when missing. One folder per program. It reports a 32 GB card, all free. */
const hal_logfs_t *hal_sim_logfs(const char *dir);

/* A pretend card that keeps only names and sizes, for the screenshots of the Developer page. */
typedef enum : uint8_t {
    LOGFS_MOCK_USUAL,   /* 3.2 MB of 6 days */
    LOGFS_MOCK_MUCH,    /* 48 MB of 71 days, for "Keep everything" */
    LOGFS_MOCK_NONE,    /* no card */
    LOGFS_MOCK_FULL,    /* a card with no room left */
} logfs_mock_t;

const hal_logfs_t *hal_sim_logfs_mock(logfs_mock_t mode);

#endif
