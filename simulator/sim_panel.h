/* Simulator only: a second window with the test controls (weather source, place, mock preset, network; the mock PC agent).
 * It never touches the dashboard's screen; it only edits a sim_ctl_t that the main loop applies, so
 * the dashboard window stays exactly what the device would show. */
#ifndef SIM_PANEL_H
#define SIM_PANEL_H

#include "lvgl.h"

typedef struct {
    bool mock;      /* weather source: false = live Open-Meteo fetch, true = a canned preset */
    int  place;     /* live source: index into sim_place() */
    int  preset;    /* mock source: index into weather_preset() */
    bool offline;   /* every HTTP request fails */
    bool changed;   /* set by the panel, cleared by whoever applies the change */
    int  pc_mode;       /* what the mock PC agent does: an agent_mode_t (mock_agent.h) */
    bool pc_changed;    /* like `changed`, but for the PC only, so it does not restart the weather */
} sim_ctl_t;

/* Opens the window and returns its display, or nullptr. The default display stays the dashboard's.
 * `ctl` must outlive the window. */
lv_display_t *sim_panel_create(sim_ctl_t *ctl);

/* Redraws the widgets from the sim_ctl_t given to sim_panel_create(), after the program changed it. */
void sim_panel_sync(void);

#endif
