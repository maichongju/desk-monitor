/* Reads one status report of a Bambu Lab printer (the JSON on device/<serial>/report) into a printer_rec_t.
 * docs/printer-design.md section 2.2. Pure C, no LVGL, no platform headers.
 *
 * A report carries only the fields that changed, apart from the full one the printer sends after a pushall request, so
 * the record is updated in place: a field that is absent is left alone. A number may arrive as a JSON number or as a
 * string, and both are read. Built against the P2S; the chamber and door fields follow the H2 layout as well. */
#ifndef BAMBU_REPORT_H
#define BAMBU_REPORT_H

#include <stddef.h>

#include "printer/printer.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum : unsigned char {
    BAMBU_REPORT_APPLIED,     /* a print report: the fields it carried were merged */
    BAMBU_REPORT_NOT_PRINT,   /* well formed, but not a print report (an info or system message); nothing changed */
    BAMBU_REPORT_MALFORMED    /* not a JSON object; nothing changed */
} bambu_report_result_t;

/* Merges the report `text` into `rec`. */
bambu_report_result_t bambu_report_apply(printer_rec_t *rec, const char *text, size_t len);

/* The message that asks the printer for a full report, for the topic device/<serial>/request. `seq` numbers the
 * request. Returns the length, or 0 when `cap` is too small. */
size_t bambu_report_pushall(char *buf, size_t cap, unsigned seq);

#ifdef __cplusplus
}
#endif
#endif
