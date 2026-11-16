#include "printer/printer.h"

#include "printer/hms.h"

#include <stdio.h>
#include <string.h>

void printer_rec_init(printer_rec_t *r)
{
    *r = (printer_rec_t){};
    r->state = PRINTER_STATE_UNKNOWN;
    r->percent = -1;
    r->remaining_min = -1;
    r->layer = -1;
    r->total_layers = -1;
    r->nozzle = r->nozzle_target = r->bed = r->bed_target = r->chamber = PRINTER_NONE;
    r->door = -1;
    r->stage = -1;
    r->speed = -1;
    r->fan = -1;
    r->nozzle_mm100 = -1;
    r->tray_now = -1;
    for (int i = 0; i < PRINTER_UNITS_MAX; i++) {
        r->humidity[i] = -1;
    }
    for (int i = 0; i < PRINTER_TRAYS_MAX; i++) {
        r->tray[i].remain = -1;
    }
    for (int i = 0; i < PRINTER_HT_MAX; i++) {
        r->ht[i].remain = -1;
    }
    r->ext.remain = -1;
}

bool printer_active(const printer_rec_t *r)
{
    return r->state == PRINTER_PREPARE || r->state == PRINTER_RUNNING || r->state == PRINTER_PAUSED;
}

bool printer_attention(const printer_rec_t *r)
{
    return r->state == PRINTER_FAILED || printer_warning_count(r) != 0;
}

int printer_tray_count(const printer_rec_t *r)
{
    int n = 0;
    for (int i = 0; i < PRINTER_TRAYS_MAX; i++) {
        n += r->tray[i].present ? 1 : 0;
    }
    for (int i = 0; i < PRINTER_HT_MAX; i++) {
        n += r->ht[i].present ? 1 : 0;
    }
    n += r->ext.present ? 1 : 0;
    return n;
}

size_t printer_fmt_remaining(char *buf, size_t cap, int32_t minutes)
{
    if (cap == 0) {
        return 0;
    }
    int n;
    if (minutes < 0) {
        n = snprintf(buf, cap, "--");
    } else if (minutes == 0) {
        n = snprintf(buf, cap, "<1m");
    } else if (minutes < 60) {
        n = snprintf(buf, cap, "%dm", (int)minutes);
    } else {
        n = snprintf(buf, cap, "%dh %02dm", (int)(minutes / 60), (int)(minutes % 60));
    }
    return n < 0 ? 0 : (size_t)n < cap ? (size_t)n : cap - 1;
}
