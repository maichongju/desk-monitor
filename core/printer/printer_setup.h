/* Setting up the printer from a phone or PC (docs/printer-design.md section 3). The owner taps "Set up printer" on the
 * device, which opens a window with a 6-digit code for ten minutes. A page in the owner's browser sends the code with the
 * Bambu access token and the printer's serial number; if the code is right and the rest checks out, the device saves
 * them (printer_creds) and closes the window.
 *
 * The code only opens the door. The device judges each try itself and closes the window after three wrong codes, so a
 * guess has to be made on the device's own network and within the window. Pure C; storage is hal_kv. */
#ifndef PRINTER_SETUP_H
#define PRINTER_SETUP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "hal.h"
#include "printer/printer_creds.h"

#ifdef __cplusplus
extern "C" {
#endif

constexpr size_t   PRINTER_SETUP_CODE_LEN = 6;            /* digits */
constexpr uint32_t PRINTER_SETUP_WINDOW_MS = 600'000;     /* typing a long token takes longer than pairing a PC */
constexpr int      PRINTER_SETUP_TRIES = 3;               /* wrong codes before the window closes */

typedef enum : uint8_t {
    PRINTER_SETUP_OK,
    PRINTER_SETUP_CLOSED,        /* no window is open (never opened, timed out, or used up its tries) */
    PRINTER_SETUP_WRONG_CODE,    /* the window may still be open; the tries left are in `tries_left` */
    PRINTER_SETUP_BAD_TOKEN,
    PRINTER_SETUP_BAD_SERIAL,
    PRINTER_SETUP_BAD_REGION,
    PRINTER_SETUP_NOT_SAVED      /* the storage refused; the window stays open for another try */
} printer_setup_result_t;

/* Why the last window closed, for the screen that showed it. */
typedef enum : uint8_t {
    PRINTER_SETUP_ENDED_CLOSED,  /* never opened, or closed by the owner */
    PRINTER_SETUP_ENDED_TIME,    /* its ten minutes are over */
    PRINTER_SETUP_ENDED_TRIES,   /* too many wrong codes */
    PRINTER_SETUP_ENDED_SAVED    /* a sign-in was saved */
} printer_setup_ended_t;

typedef struct {
    hal_kv_t           *kv;
    const hal_clock_t  *clock;
    const hal_random_t *random;
} printer_setup_cfg_t;

typedef struct {
    printer_setup_cfg_t cfg;
    bool                open;
    char                code[PRINTER_SETUP_CODE_LEN + 1];
    uint32_t            opened_ms;
    int                 tries_left;
    printer_creds_t     creds;      /* what is saved; creds.set is false when no printer is set up */
    printer_setup_ended_t ended;    /* meaningful while no window is open */
    uint32_t            revision;   /* changes whenever what the screen shows changes */
} printer_setup_t;

/* Loads the saved printer, if any. */
void printer_setup_init(printer_setup_t *s, const printer_setup_cfg_t *cfg);

/* Opens the window with a fresh code (one already open gets a new code and full tries). False when the platform has no
 * random numbers. */
[[nodiscard]] bool printer_setup_open(printer_setup_t *s);
void               printer_setup_close(printer_setup_t *s);

/* True while a code can be used. Time is checked here, so call it from the screen's refresh. */
bool     printer_setup_is_open(printer_setup_t *s);
uint32_t printer_setup_seconds_left(printer_setup_t *s);   /* 0 when closed */
const char *printer_setup_code(printer_setup_t *s);        /* "" when closed */

/* Tries `code` with the token and serial the owner typed. On OK the printer is saved, the window closes and `creds`
 * holds it. The code is checked first, so a wrong code learns nothing about the token. */
printer_setup_result_t printer_setup_submit(printer_setup_t *s, const char *code, const char *token, const char *serial,
                                            int region);

/* Reads the saved printer again: the printer link fills in the name and serial after the owner has entered the token. */
void printer_setup_refresh(printer_setup_t *s);

/* Removes the saved printer; the token is wiped from storage. */
void printer_setup_forget(printer_setup_t *s);

#ifdef __cplusplus
}
#endif
#endif
