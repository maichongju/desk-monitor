/* The memory card (microSD, FAT32), on the controller it shares with the radio. */
#ifndef BOARD_CARD_H
#define BOARD_CARD_H

#include <stdbool.h>

#include "hal.h"

#define CARD_ROOT    "/sd"
#define CARD_LOG_DIR CARD_ROOT "/dashlog"   /* the saved log's own folder */

/* Reads the card in; false without one that can be read. Never formats. Call it after the radio is up. */
bool card_start(void);
void card_stop(void);

/* The log's folder on the card, for core/logsave.h. */
const hal_logfs_t *card_logfs(void);

#endif
