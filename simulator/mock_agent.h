/* A mock PC agent behind hal_pclink_t, for the simulator: it does what the Windows agent will do (hello, then a
 * `sys` message at the interval the device asks for) and produces the same JSON, so the device code above the HAL
 * is the code that runs on the board. The values are made up. */
#ifndef MOCK_AGENT_H
#define MOCK_AGENT_H

#include <stdbool.h>
#include <stdint.h>

#include "hal.h"

typedef enum : uint8_t {
    AGENT_LIVE,      /* everything, every interval */
    AGENT_NO_GPU,    /* no gpu block */
    AGENT_MINIMAL,   /* Windows counters only: no temperatures, clocks, power, GPU or ping */
    AGENT_BAD,       /* some out-of-range values, as protocol/samples/sys-bad-values.json */
    AGENT_SLOW,      /* ignores the interval and sends every 8 s, so the record goes stale between samples */
    AGENT_SILENT,    /* connects and says hello, then sends nothing */
    AGENT_ABSENT,    /* never connects: the PC is off */
    AGENT_HOT        /* everything, with a GPU at 84 to 92 degrees */
} agent_mode_t;

typedef struct {
    hal_pclink_t        io;   /* hand this to pclink_cfg_t */
    const hal_clock_t  *clock;
    agent_mode_t        mode;
    bool                connected;
    bool                hello_sent, welcomed;
    uint32_t            interval_ms;
    uint32_t            next_ms, reconnect_ms;
    uint32_t            seq;
    float               rx_walk, tx_walk;
    unsigned            rng;
} mock_agent_t;


void mock_agent_init(mock_agent_t *a, const hal_clock_t *clock, agent_mode_t mode);

#define MOCK_AGENT_MODE_COUNT (AGENT_HOT + 1)

/* The label of a mode for the controls window ("Live", "No GPU", ...). */
const char *mock_agent_mode_label(agent_mode_t mode);

/* Changes what the agent does while running. Absent drops the connection; leaving Absent lets the agent
 * connect again, with a new handshake. The other modes keep the connection. */
void mock_agent_set_mode(mock_agent_t *a, agent_mode_t mode);

#endif
