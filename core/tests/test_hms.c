#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "printer/hms.h"

static void test_describe(void)
{
    /* the code the printer really reported: Bambu has no words for it, so neither do we */
    printer_alert_t a = hms_describe(83886592u, 196618u);   /* 0500-0200-0003-000A */
    assert(a.sev == HMS_COMMON && !a.is_error && a.text == nullptr);
    assert(strcmp(a.part, "Main board") == 0);
    assert(strcmp(a.code, "0500-0200-0003-000A") == 0);
    char t[40];
    hms_title(&a, t, sizeof t);
    assert(strcmp(t, "Main board notice") == 0);

    /* a code with words */
    a = hms_describe(0x03001A00, 0x00020002);
    assert(a.sev == HMS_SERIOUS && a.text != nullptr && strcmp(a.text, "Nozzle clogged") == 0);
    assert(strcmp(a.part, "Toolhead") == 0);
    hms_title(&a, t, sizeof t);
    assert(strcmp(t, "Nozzle clogged") == 0);
}

static void test_ams_unit_and_slot_ignored(void)
{
    /* "AMS A slot 3 filament has run out" and the same on AMS C, slot 1 */
    printer_alert_t a = hms_describe(0x07002200, 0x00020001);
    assert(a.text != nullptr && strcmp(a.text, "Filament ran out") == 0 && strcmp(a.part, "AMS A") == 0);
    a = hms_describe(0x07022000, 0x00020001);
    assert(a.text != nullptr && strcmp(a.text, "Filament ran out") == 0 && strcmp(a.part, "AMS C") == 0);
    /* a different function in the same module must not match */
    a = hms_describe(0x07004400, 0x00020001);
    assert(a.text != nullptr && strcmp(a.text, "Cutter sensor fault") == 0);
    /* the unit byte is ignored for the AMS only: on the main board a different byte is a different code */
    a = hms_describe(0x05010400, 0x00030008);
    assert(a.text == nullptr);
    /* an AMS HT */
    a = hms_describe(0x18042400, 0x00020009);
    assert(strcmp(a.part, "AMS-HT E") == 0);
}

static void test_detail(void)
{
    char d[200];
    /* Bambu has no words for the code the printer sent, so there is no detail either */
    printer_alert_t a = hms_describe(83886592u, 196618u);
    assert(a.detail == nullptr && hms_detail(&a, d, sizeof d) == 0 && d[0] == '\0');

    /* a code with words: the unit and slot come from the code (AMS B, slot 3) */
    a = hms_describe(0x07012200, 0x00020001);
    size_t n = hms_detail(&a, d, sizeof d);
    assert(n > 0 && strstr(d, "AMS B") != nullptr && strstr(d, "{") == nullptr);
    assert(strstr(d, "3") != nullptr);
    a = hms_describe(0x07002300, 0x00020001);   /* AMS A, slot 4 */
    hms_detail(&a, d, sizeof d);
    assert(strstr(d, "AMS A") != nullptr && strstr(d, "lot 4") != nullptr);

    /* a plain code */
    a = hms_describe(0x0500040000030008ull >> 32, 0x00030008);
    hms_detail(&a, d, sizeof d);
    assert(strstr(d, "door") != nullptr);

    /* a print error */
    a = print_error_describe(0x03004000);
    assert(a.detail != nullptr && hms_detail(&a, d, sizeof d) > 0);

    /* a small buffer is cut, never overrun */
    char tiny[6];
    a = hms_describe(0x05000400, 0x00030008);
    assert(hms_detail(&a, tiny, sizeof tiny) == sizeof tiny - 1 && tiny[5] == '\0');
}

static void test_words_without_a_name(void)
{
    char t[40];
    printer_alert_t a = hms_describe(0x07012200, 0x00020099);   /* a code we have no words for, on AMS B */
    assert(a.text == nullptr);
    hms_title(&a, t, sizeof t);
    assert(strcmp(t, "AMS B warning") == 0);
    hms_where(&a, t, sizeof t);
    assert(strcmp(t, "AMS B, serious") == 0);

    a = hms_describe(0x03000100, 0x00010002);
    hms_where(&a, t, sizeof t);
    assert(strcmp(t, "Heatbed, fatal") == 0);
    a = hms_describe(0x03000300, 0x00020002);
    hms_where(&a, t, sizeof t);
    assert(strcmp(t, "Toolhead, serious") == 0);
    a = hms_describe(0x03002000, 0x00010004);   /* a belt */
    hms_where(&a, t, sizeof t);
    assert(strcmp(t, "Printer, fatal") == 0);
    a = print_error_describe(0x05004003);
    hms_where(&a, t, sizeof t);
    assert(strcmp(t, "Main board, print error") == 0);
    char tiny[4];
    assert(hms_where(&a, tiny, sizeof tiny) == 3 && tiny[3] == '\0');
}

static void test_severity(void)
{
    assert(hms_severity(0x00010001) == HMS_FATAL);
    assert(hms_severity(0x00020001) == HMS_SERIOUS);
    assert(hms_severity(0x00030001) == HMS_COMMON);
    assert(hms_severity(0x00040001) == HMS_INFO);
    assert(hms_severity(0x00000001) == HMS_SEV_UNKNOWN);
    assert(hms_severity(0x00090001) == HMS_SEV_UNKNOWN);
    assert(strcmp(hms_sev_name(HMS_COMMON), "Notice") == 0);
}

static void test_print_error(void)
{
    printer_alert_t a = print_error_describe(0x03004000);
    assert(a.is_error && a.sev == HMS_FATAL && strcmp(a.code, "0300-4000") == 0);
    assert(a.text != nullptr && strcmp(a.text, "Z homing failed") == 0);
    a = print_error_describe(0x0500400E);   /* a cancelled job is a notice */
    assert(a.sev == HMS_COMMON);
    a = print_error_describe(0x12345678);   /* unknown: fatal, no words */
    assert(a.sev == HMS_FATAL && a.text == nullptr);
    char t[40];
    hms_title(&a, t, sizeof t);
    assert(strcmp(t, "Print error") == 0);
}

static void test_url(void)
{
    char u[HMS_URL_MAX];
    printer_alert_t a = hms_describe(83886592u, 196618u);
    hms_url(&a, u, sizeof u);
    assert(strcmp(u, "https://e.bambulab.com/?e=050002000003000A") == 0);
    a = print_error_describe(0x0500403F);
    hms_url(&a, u, sizeof u);
    assert(strcmp(u, "https://e.bambulab.com/?e=0500403F") == 0);
    char tiny[8];
    assert(hms_url(&a, tiny, sizeof tiny) == sizeof tiny - 1);
}

static void test_alerts_and_count(void)
{
    printer_rec_t r;
    printer_rec_init(&r);
    printer_alert_t out[PRINTER_HMS_MAX + 1];
    assert(printer_alerts(&r, out, PRINTER_HMS_MAX + 1) == 0 && printer_warning_count(&r) == 0 && !printer_attention(&r));

    /* the notice the real printer sent has no description from Bambu: skipped, as their own screens skip it */
    r.hms[0] = (printer_hms_t){83886592u, 196618u};
    r.hms_count = 1;
    assert(printer_alerts(&r, out, PRINTER_HMS_MAX + 1) == 0);
    assert(printer_warning_count(&r) == 0 && !printer_attention(&r));

    /* a notice that Bambu does describe (the door is open): listed, not a warning, no attention */
    r.hms[0] = (printer_hms_t){0x05000400, 0x00030008};
    assert(printer_alerts(&r, out, PRINTER_HMS_MAX + 1) == 1);
    assert(printer_warning_count(&r) == 0 && !printer_attention(&r));

    /* info is left out of the list altogether */
    r.hms[1] = (printer_hms_t){0x05000200, 0x00040001};
    r.hms_count = 2;
    assert(printer_alerts(&r, out, PRINTER_HMS_MAX + 1) == 1);

    /* a serious one comes first, whatever the order reported; the print error comes before it at equal rank */
    r.hms[2] = (printer_hms_t){0x03001A00, 0x00020002};
    r.hms[3] = (printer_hms_t){0x07002200, 0x00010003};   /* fatal, and Bambu has no words for it: shown, being fatal */
    r.hms_count = 4;
    r.error = 0x03004000;   /* fatal print error */
    size_t n = printer_alerts(&r, out, PRINTER_HMS_MAX + 1);
    assert(n == 4);
    assert(out[0].is_error && out[0].sev == HMS_FATAL);
    assert(!out[1].is_error && out[1].sev == HMS_FATAL);
    assert(out[2].sev == HMS_SERIOUS);
    assert(out[3].sev == HMS_COMMON);
    assert(printer_warning_count(&r) == 3 && printer_attention(&r));
    printer_alert_t first;
    assert(printer_alerts_worst(&r, &first) && first.is_error);

    /* the output limit holds */
    assert(printer_alerts(&r, out, 2) == 2);

    printer_rec_init(&r);
    assert(!printer_alerts_worst(&r, &first));

    /* a cancelled job alone is a notice, and a print error is always shown */
    printer_rec_init(&r);
    r.error = 0x0500400E;
    assert(printer_alerts(&r, out, PRINTER_HMS_MAX + 1) == 1 && printer_warning_count(&r) == 0 && !printer_attention(&r));
    r.error = 0x12345678;   /* unknown number, no words */
    assert(printer_alerts(&r, out, PRINTER_HMS_MAX + 1) == 1 && printer_warning_count(&r) == 1);

    /* an unknown severity with no description is skipped too; with one it is a warning */
    printer_rec_init(&r);
    r.hms[0] = (printer_hms_t){0x05000200, 0x00000007};
    r.hms_count = 1;
    assert(printer_alerts(&r, out, PRINTER_HMS_MAX + 1) == 0 && !printer_attention(&r));
    r.hms[0] = (printer_hms_t){0x03001A00, 0x00000002};   /* a code in the table, reported with a severity we do not know */
    assert(hms_describe(r.hms[0].attr, r.hms[0].code).detail == nullptr);   /* (not in the table: the severity is part of the code) */
}

int main(void)
{
    test_describe();
    test_ams_unit_and_slot_ignored();
    test_detail();
    test_words_without_a_name();
    test_severity();
    test_print_error();
    test_url();
    test_alerts_and_count();
    puts("test_hms: ok");
    return 0;
}
