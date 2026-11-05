/* The PC category of Settings: pair a PC agent with the device. Not paired: a "Pair a PC" button. Tapping it opens the
 * pairing window (core/system/pairing.h) and shows the 6-digit code with a countdown; the owner types it into the PC
 * agent. Paired: the PC's name, whether it is connected now, and Forget. The host runs the pclink job whether or not
 * this page is showing; the page only draws what the pairing and the link report. Only the "ui" task may call these
 * (LVGL is single threaded). */
#ifndef PAIR_PAGE_H
#define PAIR_PAGE_H

#include "lvgl.h"
#include "system/pairing.h"
#include "system/pclink.h"

#ifdef __cplusplus
extern "C" {
#endif

/* What to show. `pairing` must outlive the UI; nullptr (the default) leaves the category empty. `link` is optional:
 * with it the page says when the paired PC is connected. */
void pair_page_set(pairing_t *pairing, const pclink_t *link);

/* True when there is a pairing to show. */
bool pair_page_ready(void);

/* Fills `pane` (876 x 392, below the top bar). The page redraws itself, inside `pane`, when the pairing changes and
 * every second while a code is showing, until pair_page_leave(). */
void pair_page_build(lv_obj_t *pane);

/* Another category took the pane: stop redrawing. Safe to call when not showing. */
void pair_page_leave(void);

#ifdef __cplusplus
}
#endif
#endif
