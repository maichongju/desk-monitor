#include "home_rows.h"

#include <math.h>

static home_data_t data_of(const void *rec, rec_freshness_t age)
{
    return rec == nullptr ? HOME_DATA_LOADING : age == REC_FRESH ? HOME_DATA_READY : HOME_DATA_OLD;
}

/* A source that simply leaves when it has nothing to say: the PC, the printer, the planes. */
static bool heard(const void *rec, rec_freshness_t age)
{
    return rec != nullptr && age != REC_OFFLINE;
}

static void add(home_row_t *row, home_block_t block, home_data_t data)
{
    if (row->count < 2) {
        row->block[row->count] = block;
        row->data[row->count++] = data;
    }
}

/* Whether the PC is at or past the warning temperature; fills the hot fields when it is. */
static bool pc_hot(const sys_rec_t *sys, int limit, home_rows_t *out)
{
    int cpu = sys->cpu_temp.valid ? (int)lroundf(sys->cpu_temp.v) : INT16_MIN;
    int gpu = sys->gpu_temp.valid ? (int)lroundf(sys->gpu_temp.v) : INT16_MIN;
    int hottest = gpu >= cpu ? gpu : cpu;
    if (hottest < limit) {
        return false;
    }
    out->hot_gpu = gpu >= cpu;
    out->hot_temp = hottest;
    out->hot_limit = limit;
    return true;
}

static home_lit_t print_alert(const printer_rec_t *p)
{
    switch (p->state) {
    case PRINTER_FAILED:
        return HOME_LIT_PRINT_FAILED;
    case PRINTER_PAUSED:
        return HOME_LIT_PRINT_PAUSED;
    case PRINTER_RUNNING:
        return p->remaining_min >= 0 && p->remaining_min <= HOME_PRINT_NEAR_MIN ? HOME_LIT_PRINT_NEAR : HOME_LIT_NONE;
    default:
        return HOME_LIT_NONE;
    }
}

void home_rows_decide(const home_input_t *in, home_rows_t *out)
{
    const settings_t *s = in->settings;
    *out = (home_rows_t){};

    out->weather = data_of(in->weather, in->weather_age);
    if (out->weather == HOME_DATA_READY) {
        opt_i16_t now = {};
        if (in->time != nullptr) {
            now = (opt_i16_t){.valid = true, .v = (int16_t)(in->time->hour * 60 + in->time->minute)};
        }
        out->precip_until = weather_precip_stops(in->weather, now);
    }

    bool pc = s->v.home_pc_on != 0 && heard(in->sys, in->sys_age);
    bool print = s->v.home_printer_on != 0 && heard(in->printer, in->printer_age) &&
                 (printer_active(in->printer) || in->printer->state == PRINTER_FAILED);
    bool plane = s->v.home_plane_on != 0 && heard(in->flights, in->flights_age) && in->flights->count > 0;
    bool focus = in->focus != nullptr && in->focus->state != FOCUS_IDLE;

    int watched = settings_watch_count(s);
    int stocks = s->v.home_stocks_on != 0 ? (watched < HOME_STOCKS_MAX ? watched : HOME_STOCKS_MAX) : 0;
    home_data_t stocks_data = data_of(in->stocks, in->stocks_age);
    if (stocks > 0 && stocks_data == HOME_DATA_READY) {
        bool any = false;
        for (int i = 0; i < stocks && i < in->stocks->count; i++) {
            any = any || in->stocks->s[i].have;
        }
        stocks_data = any ? HOME_DATA_READY : HOME_DATA_LOADING;
    }

    /* The bottom row. */
    home_row_t *bottom = &out->bottom;
    home_lit_t alert = in->focus != nullptr && in->focus->done ? HOME_LIT_FOCUS_UP
                       : print                                 ? print_alert(in->printer)
                                                               : HOME_LIT_NONE;
    home_data_t print_data = data_of(in->printer, in->printer_age);
    home_data_t plane_data = data_of(in->flights, in->flights_age);
    if (alert == HOME_LIT_FOCUS_UP) {
        add(bottom, HOME_BLOCK_FOCUS, HOME_DATA_READY);
    } else if (alert != HOME_LIT_NONE) {
        add(bottom, HOME_BLOCK_PRINT, print_data);
    } else {
        if (print) {
            add(bottom, HOME_BLOCK_PRINT, print_data);
        }
        if (focus) {
            add(bottom, HOME_BLOCK_FOCUS, HOME_DATA_READY);
        }
        if (plane) {
            add(bottom, HOME_BLOCK_PLANE, plane_data);   /* dropped when the row is already full */
        }
    }
    bottom->lit = alert;

    /* The top row, and what fills an empty bottom row. */
    home_row_t *top = &out->top;
    bool hot = pc && pc_hot(in->sys, settings_pc_hot_degrees(s), out);
    if (hot) {
        add(top, HOME_BLOCK_PC, data_of(in->sys, in->sys_age));
        top->lit = HOME_LIT_PC_HOT;
    } else if (pc) {
        add(top, HOME_BLOCK_PC, data_of(in->sys, in->sys_age));
    } else {
        add(top, HOME_BLOCK_DAYS, out->weather);
    }
    if (stocks > 0 && bottom->count == 0) {
        add(bottom, HOME_BLOCK_STOCKS, stocks_data);
        out->stock_count = stocks;
    } else if (stocks > 0 && !hot) {
        add(top, HOME_BLOCK_STOCKS, stocks_data);
        out->stock_count = stocks;
    } else if (pc && bottom->count == 0) {
        add(bottom, HOME_BLOCK_DAYS, out->weather);
    }
}
