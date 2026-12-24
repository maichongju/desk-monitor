#include "home_rows.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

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

bool home_hot(bool was_hot, int degrees, int limit)
{
    return was_hot ? degrees > limit - HOME_HOT_MARGIN : degrees >= limit;
}

/* Whether the PC is too hot; fills the hot fields when it is. A warning that is on stays on until the PC is clearly
 * cooler. */
static bool pc_hot(const sys_rec_t *sys, int limit, bool was_hot, home_rows_t *out)
{
    int cpu = sys->cpu_temp.valid ? (int)lroundf(sys->cpu_temp.v) : INT16_MIN;
    int gpu = sys->gpu_temp.valid ? (int)lroundf(sys->gpu_temp.v) : INT16_MIN;
    int hottest = gpu >= cpu ? gpu : cpu;
    if (!home_hot(was_hot, hottest, limit)) {
        return false;
    }
    out->hot_gpu = gpu >= cpu;
    out->hot_temp = hottest;
    out->hot_limit = limit;
    return true;
}

/* Whether the failure of `p` is the one that was tapped away. */
bool home_failure_dismissed(const home_memory_t *m, const printer_rec_t *p)
{
    return m->failure_dismissed && strcmp(m->failed_task, p->task_id) == 0 && strcmp(m->failed_file, p->file) == 0;
}

void home_dismiss_failure(home_memory_t *memory, const printer_rec_t *printer)
{
    memory->failure_dismissed = true;
    snprintf(memory->failed_task, sizeof memory->failed_task, "%s", printer->task_id);
    snprintf(memory->failed_file, sizeof memory->failed_file, "%s", printer->file);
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
    if (in->memory != nullptr) {
        out->memory = *in->memory;
    }

    out->weather = data_of(in->weather, in->weather_age);
    if (out->weather == HOME_DATA_READY) {
        opt_i16_t now = {};
        if (in->time != nullptr) {
            now = (opt_i16_t){.valid = true, .v = (int16_t)(in->time->hour * 60 + in->time->minute)};
        }
        out->precip_until = weather_precip_stops(in->weather, now);
    }

    bool pc = s->v.home_pc_on != 0 && heard(in->sys, in->sys_age);
    if (in->printer != nullptr && in->printer->state != PRINTER_FAILED &&
        in->printer->state != PRINTER_STATE_UNKNOWN) {
        out->memory.failure_dismissed = false;   /* it went on to something else: the next failure is a new one */
    }
    bool failed = in->printer != nullptr && in->printer->state == PRINTER_FAILED &&
                  !home_failure_dismissed(&out->memory, in->printer);
    bool print = s->v.home_printer_on != 0 && heard(in->printer, in->printer_age) &&
                 (printer_active(in->printer) || failed);
    bool plane = s->v.home_plane_on != 0 && heard(in->flights, in->flights_age) && in->flights->count > 0;
    bool waiting = s->v.home_plane_on != 0 && in->flights == nullptr && out->weather == HOME_DATA_LOADING;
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
        if (s->v.home_usage_on != 0 && in->usage != nullptr && usage_count(in->usage) > 0) {
            bool old = usage_age_s(in->usage, in->usage_age_ms) > USAGE_OLD_AFTER_S;
            add(bottom, HOME_BLOCK_USAGE, old ? HOME_DATA_OLD : HOME_DATA_READY);
        }
        if (plane || waiting) {
            add(bottom, HOME_BLOCK_PLANE, plane_data);   /* dropped when the row is already full */
        }
    }
    bottom->lit = alert;

    /* The top row, and what fills an empty bottom row. */
    home_row_t *top = &out->top;
    bool hot = pc && pc_hot(in->sys, settings_pc_hot_degrees(s), out->memory.hot, out);
    out->memory.hot = hot;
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

    bool old_stocks = out->stock_count > 0 && stocks_data == HOME_DATA_OLD;
    out->note = in->wifi_lost                                 ? HOME_NOTE_NO_WIFI
                : out->weather == HOME_DATA_OLD || old_stocks ? HOME_NOTE_OLD
                                                              : HOME_NOTE_NONE;
    if (out->note != HOME_NOTE_NONE) {
        uint32_t weather_age = in->weather != nullptr ? in->weather_age_ms : 0;
        uint32_t stocks_age = out->stock_count > 0 && in->stocks != nullptr ? in->stocks_age_ms : 0;
        out->note_age_ms = weather_age > stocks_age ? weather_age : stocks_age;
    }
}
