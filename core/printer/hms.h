/* Warnings of a Bambu Lab printer in words the screen can show. The printer reports two kinds of code: health
 * messages (HMS, two 32-bit numbers `attr` and `code`) and one print error (one 32-bit number). The screen is small, so
 * each code gets only a few words of our own, and a link to Bambu's page for it (shown as a QR code). A code with no
 * words of ours still shows the part of the printer and the severity, which come from the code itself.
 * Pure C, no LVGL. docs/printer-design.md. */
#ifndef HMS_H
#define HMS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "printer/printer.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum : uint8_t {
    HMS_SEV_UNKNOWN = 0,   /* a value this software does not know: treated as a warning, never hidden */
    HMS_FATAL = 1,
    HMS_SERIOUS = 2,
    HMS_COMMON = 3,        /* a notice */
    HMS_INFO = 4           /* not shown */
} hms_sev_t;

constexpr int HMS_PART_MAX = 20;   /* "AMS-HT E", "Main board" and the terminator */
constexpr int HMS_CODE_MAX = 24;   /* "0500-0200-0003-000A" and the terminator */
constexpr int HMS_URL_MAX = 80;

/* One thing to tell the owner. */
typedef struct {
    hms_sev_t   sev;
    bool        is_error;              /* the print error, not a health message */
    const char *text;                  /* a few words of ours, or nullptr when there are none for this code */
    const char *detail;                /* Bambu's sentence for the code, or nullptr; use hms_detail() to read it */
    char        part[HMS_PART_MAX];    /* where it comes from: "Main board", "AMS A", "Toolhead", "Printer" */
    char        code[HMS_CODE_MAX];    /* as the printer's own screen writes it */
    uint32_t    attr, num;             /* the raw numbers (for an error: attr 0, num = the error) */
} printer_alert_t;

/* Severity of a health message: the upper half of its `code`. */
[[nodiscard]] hms_sev_t hms_severity(uint32_t code);

/* "Fatal", "Serious", "Notice", "Info" or "Warning" for an unknown severity. */
[[nodiscard]] const char *hms_sev_name(hms_sev_t sev);

/* Describes one health message or the print error. Always fills everything but `text`, which may be nullptr. */
[[nodiscard]] printer_alert_t hms_describe(uint32_t attr, uint32_t code);
[[nodiscard]] printer_alert_t print_error_describe(uint32_t error);

/* Bambu's sentence for an alert, with the unit and slot filled in ("AMS B slot 3 filament has run out..."). Empty when
 * Bambu has none for the code. The text is generated into hms_table.c by tools/gen_hms_table.py. */
size_t hms_detail(const printer_alert_t *a, char *buf, size_t cap);

/* What to show for an alert: its text, or "<part> warning" when there is none ("AMS B warning", "Main board notice"). */
size_t hms_title(const printer_alert_t *a, char *buf, size_t cap);

/* Where it comes from and how bad it is: "AMS A, serious", "Main board, print error". */
size_t hms_where(const printer_alert_t *a, char *buf, size_t cap);

/* The address behind the QR code: Bambu's own redirect, which opens the wiki page of the code when it has one and its
 * list of codes when it has not. At most HMS_URL_MAX bytes. */
size_t hms_url(const printer_alert_t *a, char *buf, size_t cap);

/* What the record holds, worst first: the print error, then the health messages by severity (fatal, serious, unknown,
 * then notices). Left out: info messages, and health messages that Bambu has no description for (they are not fatal;
 * Bambu's own screens show nothing for them either). Returns how many were written (at most `cap`). */
size_t printer_alerts(const printer_rec_t *r, printer_alert_t *out, size_t cap);

/* The first of them, without room for all; false when there is none. */
[[nodiscard]] bool printer_alerts_worst(const printer_rec_t *r, printer_alert_t *out);

/* How many of them are warnings (not notices): a print error that is fatal or serious, and the health messages that
 * are fatal, serious or unknown and shown. */
[[nodiscard]] int printer_warning_count(const printer_rec_t *r);

#ifdef __cplusplus
}
#endif
#endif
