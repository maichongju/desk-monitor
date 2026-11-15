/* The Printer category of Settings: set up the printer from a phone or PC. Not set up: a "Set up printer" button. Tapping
 * it opens the setup window (core/printer/printer_setup.h) and shows a QR code for the setup page, its address and the
 * 6-digit code with a countdown. Set up: the printer's serial tail and when the sign-in runs out, and a way to remove it.
 * The page only draws what the setup reports. Only the "ui" task may call these (LVGL is single threaded). */
#ifndef PRINTER_SETUP_PAGE_H
#define PRINTER_SETUP_PAGE_H

#include "lvgl.h"
#include "printer/printer_setup.h"

#ifdef __cplusplus
extern "C" {
#endif

/* What to show. `setup` must outlive the UI; nullptr (the default) leaves the category empty. `url` is the address of the
 * device's setup page as a phone reaches it (for example "http://192.168.1.20/printer-setup"); it is copied, and the QR
 * code and the line under it are made from it. */
void printer_setup_page_set(printer_setup_t *setup, const char *url);

/* True when there is a setup to show. */
bool printer_setup_page_ready(void);

/* Fills `pane` (876 x 392, below the top bar). The page redraws itself, inside `pane`, when the setup changes and every
 * second while a code is showing, until printer_setup_page_leave(). */
void printer_setup_page_build(lv_obj_t *pane);

/* Another category took the pane: stop redrawing. Safe to call when not showing. */
void printer_setup_page_leave(void);

#ifdef __cplusplus
}
#endif
#endif
