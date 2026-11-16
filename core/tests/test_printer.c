#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "printer/printer.h"

static void remaining(int32_t min, const char *want)
{
    char b[16];
    printer_fmt_remaining(b, sizeof b, min);
    if (strcmp(b, want) != 0) {
        fprintf(stderr, "remaining %d: got '%s', want '%s'\n", min, b, want);
    }
    assert(strcmp(b, want) == 0);
}

int main(void)
{
    printer_rec_t r;
    printer_rec_init(&r);
    /* Nothing heard: everything is missing, never 0. */
    assert(r.state == PRINTER_STATE_UNKNOWN);
    assert(r.percent == -1 && r.remaining_min == -1 && r.layer == -1 && r.total_layers == -1);
    assert(r.nozzle == PRINTER_NONE && r.bed == PRINTER_NONE && r.chamber == PRINTER_NONE);
    assert(r.nozzle_target == PRINTER_NONE && r.bed_target == PRINTER_NONE);
    assert(r.door == -1 && r.error == 0 && r.hms_count == 0 && r.file[0] == '\0');
    assert(printer_tray_count(&r) == 0);
    for (int i = 0; i < PRINTER_TRAYS_MAX; i++) {
        assert(!r.tray[i].present && r.tray[i].remain == -1);
    }
    assert(!printer_active(&r) && !printer_attention(&r));

    r.state = PRINTER_RUNNING;
    assert(printer_active(&r));
    r.state = PRINTER_PAUSED;
    assert(printer_active(&r));
    r.state = PRINTER_PREPARE;
    assert(printer_active(&r));
    r.state = PRINTER_FINISHED;
    assert(!printer_active(&r) && !printer_attention(&r));
    r.state = PRINTER_FAILED;
    assert(printer_attention(&r));
    r.state = PRINTER_IDLE;
    assert(!printer_attention(&r));
    r.error = 0x0500'4003;
    assert(printer_attention(&r));
    r.error = 0;
    r.hms_count = 1;
    assert(!printer_attention(&r));   /* a message Bambu has no description for is skipped */
    r.hms[0] = (printer_hms_t){0x03001A00, 0x00020002};   /* "Nozzle clogged", serious */
    assert(printer_attention(&r));

    r.tray[0].present = true;
    r.tray[5].present = true;
    assert(printer_tray_count(&r) == 2);

    remaining(-1, "--");
    remaining(0, "<1m");
    remaining(1, "1m");
    remaining(45, "45m");
    remaining(59, "59m");
    remaining(60, "1h 00m");
    remaining(65, "1h 05m");
    remaining(750, "12h 30m");

    char tiny[4];
    assert(printer_fmt_remaining(tiny, sizeof tiny, 750) == 3);   /* cut to fit, still terminated */
    assert(tiny[3] == '\0');
    assert(printer_fmt_remaining(tiny, 0, 5) == 0);

    printf("test_printer OK\n");
    return 0;
}
