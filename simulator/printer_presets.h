/* Simulator only: canned printer states for the Printer page. Each is built by replaying hand-written reports through
 * bambu_report_apply(), as the stream from a real printer will be, so the parser is exercised too. `--printer-mock n`
 * publishes one and keeps it fresh (a stale preset is published once and left to age). */
#ifndef PRINTER_PRESETS_H
#define PRINTER_PRESETS_H

#include "printer/printer.h"

constexpr int PRINTER_PRESET_COUNT = 13;

const char *printer_preset_name(int index);

/* Fills `rec` for the state `index`: 0 printing with four spools, 1 idle, 2 paused, 3 finished, 4 failed with an error
 * code and the door open, 5 printing but stale (the caller publishes it as cached), 6 printing and progressing (see
 * printer_preset_advance), 7 the bare minimum: no chamber sensor, no AMS, 8 changing filament, 9 three units (two AMS and
 * an AMS HT), 10 printing from the back spool, 11 no AMS at all, 12 ready with four AMS, two AMS HT and the back spool.
 * False when out of range. */
bool printer_preset_fill(int index, printer_rec_t *rec);

/* Preset 6: applies the small report that moves the print on by one step. */
void printer_preset_advance(printer_rec_t *rec);

#endif
