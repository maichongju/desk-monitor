#include "printer/printer_view.h"

#include <stdio.h>
#include <string.h>

/* ---- which screen ---- */

static printer_view_state_t report_state(const printer_view_input_t *in)
{
    if (in->heard) {
        return in->freshness == REC_FRESH ? PRINTER_VIEW_LIVE : PRINTER_VIEW_OFFLINE;
    }
    if (in->wifi_lost) {
        return PRINTER_VIEW_NO_WIFI;
    }
    return in->waited_ms < PRINTER_VIEW_WAIT_MS ? PRINTER_VIEW_LOADING : PRINTER_VIEW_NO_REPORT;
}

printer_view_state_t printer_view_state(const printer_view_input_t *in)
{
    if (!in->have_link) {
        return report_state(in);
    }
    switch (in->link) {
    case PRINTER_LINK_OFF:   /* what a removed printer last reported is not shown */
        return in->just_saved ? PRINTER_VIEW_FINDING : PRINTER_VIEW_NOT_SET_UP;
    case PRINTER_LINK_REFUSED:
        return in->just_saved ? PRINTER_VIEW_FINDING : PRINTER_VIEW_SIGN_IN;
    case PRINTER_LINK_FINDING:
        return PRINTER_VIEW_FINDING;
    case PRINTER_LINK_CHOOSE:
        return PRINTER_VIEW_CHOOSE;
    case PRINTER_LINK_NO_PRINTER:
        return PRINTER_VIEW_NONE;
    case PRINTER_LINK_UNREACHABLE:
        return in->wifi_lost ? PRINTER_VIEW_NO_WIFI : PRINTER_VIEW_NO_ANSWER;
    case PRINTER_LINK_DOWN:
    case PRINTER_LINK_CONNECTING:
    case PRINTER_LINK_ONLINE:
        break;
    }
    return report_state(in);
}

bool printer_view_waits(const printer_view_input_t *in)
{
    return !in->have_link || in->link == PRINTER_LINK_DOWN || in->link == PRINTER_LINK_CONNECTING ||
           in->link == PRINTER_LINK_ONLINE;
}

bool printer_view_message(printer_view_state_t s, printer_message_t *out)
{
    switch (s) {
    case PRINTER_VIEW_NOT_SET_UP:
        *out = (printer_message_t){"Add your printer", "Sign in once with your phone. Bambu Lab printers only.", "Set up printer"};
        return true;
    case PRINTER_VIEW_SIGN_IN:
        *out = (printer_message_t){"Sign in again", "Bambu Lab ended the last sign-in. Your settings are kept.", "Sign in"};
        return true;
    case PRINTER_VIEW_FINDING:
        *out = (printer_message_t){"Looking for it", "Asking Bambu which printers are on your account.", nullptr};
        return true;
    case PRINTER_VIEW_NONE:
        *out = (printer_message_t){"No printer found", "Add it in the Bambu Handy app first, then try again.", "Try again"};
        return true;
    case PRINTER_VIEW_NO_ANSWER:
        *out = (printer_message_t){"No answer from Bambu", "It tries again by itself. Your settings are kept.", nullptr};
        return true;
    case PRINTER_VIEW_NO_REPORT:
        *out = (printer_message_t){"Printer is offline", "This page fills in by itself when it is on and connected.", nullptr};
        return true;
    case PRINTER_VIEW_NO_WIFI:
        *out = (printer_message_t){"No Wi-Fi", "This page fills in by itself once the Wi-Fi is back.", nullptr};
        return true;
    case PRINTER_VIEW_LOADING:
    case PRINTER_VIEW_LIVE:
    case PRINTER_VIEW_OFFLINE:
    case PRINTER_VIEW_CHOOSE:
        break;
    }
    return false;
}

void printer_setup_message(printer_setup_ended_t ended, printer_message_t *out)
{
    const char *sentence = "It is closed", *hint = "Start again to get a new number.";
    if (ended == PRINTER_SETUP_ENDED_TIME) {
        sentence = "Time is up";
        hint = "The number was valid for ten minutes. Start again to get a new one.";
    } else if (ended == PRINTER_SETUP_ENDED_TRIES) {
        sentence = "Wrong number";
        hint = "It was typed wrong three times. Start again to get a new one.";
    }
    *out = (printer_message_t){sentence, hint, "Start again"};
}

void printer_valid_note(char *buf, size_t cap, uint32_t seconds)
{
    snprintf(buf, cap, "Valid for %u:%02u", (unsigned)(seconds / 60), (unsigned)(seconds % 60));
}

/* ---- the progress block ---- */

const char *printer_stage_words(int stage)
{
    switch (stage) {   /* the numbers are those of Bambu Studio */
    case 1:  return "Levelling the bed";
    case 2:  return "Heating the bed";
    case 3:  return "Sweeping the axes";
    case 4:  return "Changing filament";
    case 7:  return "Heating the nozzle";
    case 8:
    case 19: return "Calibrating flow";
    case 9:  return "Scanning the bed";
    case 10: return "Inspecting layer 1";
    case 11: return "Detecting the plate";
    case 12:
    case 18: return "Calibrating lidar";
    case 13: return "Homing";
    case 14: return "Cleaning the nozzle";
    case 15: return "Checking temperature";
    case 22: return "Unloading filament";
    case 24: return "Loading filament";
    case 29: return "Cooling the chamber";
    case 40: return "Levelling the hot bed";
    case 49: return "Heating the chamber";
    case 50: return "Cooling the bed";
    case 52: return "Checking material";
    case 54: return "Waiting for the bed";
    case 63: return "Waiting for the chamber";
    case 64: return "Preparing the hotend";
    case 69: return "Cooling the nozzle";
    case 76: return "Pre-extruding";
    case 77: return "Preparing the AMS";
    default: return "";
    }
}

/* Why the print is paused and what to do, from the stage; nullptr when the stage does not say. */
static const char *pause_words(int stage)
{
    switch (stage) {
    case 6:  return "Filament ran out, load a new spool";
    case 17: return "Front cover is off, put it back";
    case 20: return "Nozzle temperature fault";
    case 21: return "Bed temperature fault";
    case 23: return "The toolhead lost its position";
    case 26: return "AMS is not connected";
    case 27: return "Hotend fan is too slow";
    case 28: return "Chamber temperature fault";
    case 32: return "Filament stuck to the nozzle";
    case 33: return "Filament cutter fault";
    case 34: return "First layer has a fault";
    case 35: return "Nozzle is clogged";
    default: return nullptr;
    }
}

/* A print that has begun but lays no plastic yet. Some printers call this running; then the layer is still 0. */
static bool getting_ready(const printer_rec_t *r)
{
    return r->state == PRINTER_PREPARE || (r->state == PRINTER_RUNNING && r->layer <= 0 && r->percent <= 0 &&
                                           printer_stage_words(r->stage)[0] != '\0');
}

/* The name of the worst thing the printer reports; "" for nothing. */
static void worst(const printer_rec_t *r, char *buf, size_t cap)
{
    printer_alert_t first;
    buf[0] = '\0';
    if (printer_alerts_worst(r, &first)) {
        (void)hms_title(&first, buf, cap);
    }
}

static void paused(const printer_rec_t *r, printer_progress_t *out)
{
    out->look = PRINTER_LOOK_PAUSED;
    if (r->remaining_min >= 0) {
        char left[16];
        (void)printer_fmt_remaining(left, sizeof left, r->remaining_min);
        snprintf(out->over, sizeof out->over, "%s left", left);
    } else {
        snprintf(out->over, sizeof out->over, "Print");
    }
    snprintf(out->word, sizeof out->word, "Paused");
    const char *why = pause_words(r->stage);
    if (why != nullptr) {
        snprintf(out->under, sizeof out->under, "%s", why);
    } else {
        worst(r, out->under, sizeof out->under);
    }
    if (out->under[0] == '\0') {
        snprintf(out->under, sizeof out->under, "Resume it on the printer");
    }
}

static void failed(const printer_rec_t *r, printer_progress_t *out)
{
    out->look = PRINTER_LOOK_FAILED;
    if (r->layer >= 0) {
        snprintf(out->over, sizeof out->over, "Stopped at layer %d", r->layer);
    } else {
        snprintf(out->over, sizeof out->over, "Print");
    }
    snprintf(out->word, sizeof out->word, "Failed");
    if (r->error != 0) {   /* its name is in the title bar */
        printer_alert_t e = print_error_describe(r->error);
        snprintf(out->under, sizeof out->under, "Error %s", e.code);
    } else {
        worst(r, out->under, sizeof out->under);
    }
    if (out->under[0] == '\0') {
        snprintf(out->under, sizeof out->under, "Look at the printer");
    }
}

static void words(printer_progress_t *out, const char *over, const char *word, const char *under)
{
    snprintf(out->over, sizeof out->over, "%s", over);
    snprintf(out->word, sizeof out->word, "%s", word);
    snprintf(out->under, sizeof out->under, "%s", under);
}

void printer_progress(const printer_rec_t *r, printer_view_state_t s, const char *done, printer_progress_t *out)
{
    *out = (printer_progress_t){.ring = true, .percent = r->percent};
    if (s == PRINTER_VIEW_OFFLINE) {
        out->ring = false;
        words(out, "Printer", "Offline", "Fills in by itself when it is back");
        return;
    }
    const char *stage = printer_stage_words(r->stage);
    switch (r->state) {
    case PRINTER_PREPARE:
    case PRINTER_RUNNING:
        if (getting_ready(r)) {
            words(out, "Getting ready", "Starting", stage[0] != '\0' ? stage : "Preparing the print");
        } else {
            char left[16];
            (void)printer_fmt_remaining(left, sizeof left, r->remaining_min);
            words(out, "Time left", left, stage[0] != '\0' ? stage : done);
        }
        break;
    case PRINTER_PAUSED:
        paused(r, out);
        break;
    case PRINTER_FAILED:
        failed(r, out);
        break;
    case PRINTER_FINISHED:
        out->look = PRINTER_LOOK_DONE;
        out->percent = 100;
        words(out, "Print finished", "Done", "");
        if (r->total_layers > 0) {
            snprintf(out->under, sizeof out->under, "%d layers", r->total_layers);
        }
        break;
    case PRINTER_IDLE:
        out->ring = false;
        words(out, "Nothing printing", "Ready", "Printer is on and connected");
        break;
    case PRINTER_STATE_UNKNOWN:
        out->ring = false;
        words(out, "Printer", "--", "Waiting for it to say what it does");
        break;
    }
}

void printer_layer_line(char *buf, size_t cap, const printer_rec_t *r)
{
    bool printing = printer_active(r);
    if (printing && getting_ready(r)) {
        snprintf(buf, cap, "New print");
    } else if ((printing || r->state == PRINTER_FAILED) && r->layer >= 0) {
        if (r->total_layers > 0) {
            snprintf(buf, cap, "Layer %d of %d", r->layer, r->total_layers);
        } else {
            snprintf(buf, cap, "Layer %d", r->layer);
        }
    } else {
        snprintf(buf, cap, "%s", printing ? "Layer --" : "Last print");
    }
}

bool printer_picture_dim(const printer_rec_t *r, printer_view_state_t s)
{
    return s == PRINTER_VIEW_OFFLINE || !(printer_active(r) || r->state == PRINTER_FINISHED);
}

void printer_heard_note(char *buf, size_t cap, uint32_t age_ms, bool wifi_lost)
{
    unsigned minutes = (unsigned)(age_ms / 60'000), hours = minutes / 60, days = hours / 24;
    char age[16] = "";
    if (days > 0) {
        snprintf(age, sizeof age, days == 1 ? "%u day" : "%u days", days);
    } else if (hours > 0) {
        snprintf(age, sizeof age, "%u h", hours);
    } else if (minutes > 0) {
        snprintf(age, sizeof age, "%u min", minutes);
    }
    if (wifi_lost) {
        snprintf(buf, cap, age[0] != '\0' ? "No Wi-Fi, %s" : "No Wi-Fi", age);
    } else {
        snprintf(buf, cap, age[0] != '\0' ? "Last heard %s ago" : "Last heard just now", age);
    }
}

void printer_target_words(char *buf, size_t cap, int degrees)
{
    if (degrees == PRINTER_NONE) {
        snprintf(buf, cap, "%s", "");
    } else {
        snprintf(buf, cap, degrees == 0 ? "off" : "to %d\xC2\xB0", degrees);
    }
}

printer_heat_t printer_heat(int now, int target, int cold, printer_heat_t before)
{
    if (now == PRINTER_NONE || target == PRINTER_NONE) {
        return PRINTER_HEAT_COLD;
    }
    bool heating = before == PRINTER_HEAT_HEATING, cooling = before == PRINTER_HEAT_COOLING;
    if (target <= 0) {
        return now > cold + (cooling ? 0 : 2) ? PRINTER_HEAT_COOLING : PRINTER_HEAT_COLD;
    }
    if (now < target - (heating ? 1 : 3)) {
        return PRINTER_HEAT_HEATING;
    }
    /* more slack above: a heater runs over a little by itself */
    if (now > target + (cooling ? 2 : 5)) {
        return PRINTER_HEAT_COOLING;
    }
    return now > cold ? PRINTER_HEAT_HOT : PRINTER_HEAT_COLD;
}

/* ---- filament ---- */

int printer_units(const printer_rec_t *r, printer_unit_t out[PRINTER_UNIT_LIST_MAX])
{
    constexpr int AMS_MAX = PRINTER_TRAYS_MAX / 4;
    int n = 0;
    for (int i = 0; i < AMS_MAX + PRINTER_HT_MAX; i++) {
        if ((r->units & (1u << i)) == 0) {
            continue;
        }
        bool ht = i >= AMS_MAX;
        out[n++] = (printer_unit_t){.kind = ht ? PRINTER_UNIT_HT : PRINTER_UNIT_AMS,
                                    .index = (uint8_t)(ht ? i - AMS_MAX : i),
                                    .slots = ht ? 1 : 4,
                                    .humidity = r->humidity[i],
                                    .tray = ht ? &r->ht[i - AMS_MAX] : &r->tray[i * 4]};
    }
    if (r->ext.present) {
        out[n++] = (printer_unit_t){.kind = PRINTER_UNIT_BACK, .slots = 1, .humidity = -1, .tray = &r->ext};
    }
    return n;
}

int printer_unit_feeding(const printer_rec_t *r, const printer_unit_t *units, int n, int *slot)
{
    int now = r->tray_now;
    *slot = -1;
    if (now < 0 || !printer_active(r)) {   /* nothing feeds a printer that does not print */
        return -1;
    }
    for (int i = 0; i < n; i++) {
        const printer_unit_t *u = &units[i];
        bool here = u->kind == PRINTER_UNIT_BACK ? now == PRINTER_TRAY_EXTERNAL
                    : u->kind == PRINTER_UNIT_HT ? now == 128 + u->index
                                                 : now < PRINTER_TRAYS_MAX && now / 4 == u->index;
        if (here) {
            *slot = u->kind == PRINTER_UNIT_AMS ? now % 4 : 0;
            return i;
        }
    }
    return -1;
}

int printer_unit_shown(const printer_rec_t *r, const printer_unit_t *units, int n, int previous)
{
    int slot, feeding = printer_unit_feeding(r, units, n, &slot);
    if (feeding >= 0) {
        return feeding;
    }
    if (printer_active(r) && previous >= 0 && previous < n) {
        return previous;
    }
    return n > 0 ? 0 : -1;
}

static int ams_count(const printer_unit_t *units, int n)
{
    int count = 0;
    for (int i = 0; i < n; i++) {
        count += units[i].kind != PRINTER_UNIT_BACK;
    }
    return count;
}

void printer_unit_name(char *buf, size_t cap, const printer_unit_t *units, int n, int shown)
{
    int count = ams_count(units, n);   /* the back spool is the last in the list, so the places before it stay */
    buf[0] = '\0';
    if (count > 1 && shown >= 0 && units[shown].kind != PRINTER_UNIT_BACK) {
        snprintf(buf, cap, units[shown].kind == PRINTER_UNIT_HT ? "AMS HT, %d of %d" : "AMS %d of %d", shown + 1, count);
    }
}

int printer_overview(const printer_rec_t *r, printer_view_state_t s, printer_tile_t out[PRINTER_TILES_MAX])
{
    printer_unit_t units[PRINTER_UNIT_LIST_MAX];
    int n = printer_units(r, units), tiles = 0;
    if (s != PRINTER_VIEW_LIVE || r->state != PRINTER_IDLE || ams_count(units, n) < 2) {
        return 0;
    }
    for (int i = 0; i < n; i++) {
        const printer_unit_t *u = &units[i];
        if (u->kind == PRINTER_UNIT_HT && tiles > 0 && strcmp(out[tiles - 1].name, "AMS HT") == 0) {
            out[tiles - 1].tray[out[tiles - 1].slots++] = u->tray;
            out[tiles - 1].humidity = -1;   /* each has its own */
            continue;
        }
        printer_tile_t *t = &out[tiles++];
        *t = (printer_tile_t){.humidity = u->humidity, .slots = u->slots};
        for (int k = 0; k < u->slots; k++) {
            t->tray[k] = &u->tray[k];
        }
        if (u->kind == PRINTER_UNIT_AMS) {
            snprintf(t->name, sizeof t->name, "AMS %c", 'A' + u->index);
        } else {
            snprintf(t->name, sizeof t->name, "%s", u->kind == PRINTER_UNIT_HT ? "AMS HT" : "Back spool");
        }
    }
    return tiles;
}

void printer_slot_words(const printer_tray_t *t, printer_slot_room_t room, bool back, printer_slot_t *out)
{
    *out = (printer_slot_t){};
    if (!t->present) {
        snprintf(out->name, sizeof out->name, room == PRINTER_SLOT_SHORT ? "None" : "Empty");
        snprintf(out->amount, sizeof out->amount, "--");
        return;
    }
    const char *kind = room == PRINTER_SLOT_ALONE && t->name[0] != '\0' ? t->name : t->type;
    out->low = !back && t->remain >= 0 && t->remain <= PRINTER_LOW_PERCENT;
    snprintf(out->name, sizeof out->name, "%s%s", kind[0] != '\0' ? kind : "--",
             out->low && room != PRINTER_SLOT_SHORT ? ", low" : "");
    if (back && room != PRINTER_SLOT_SHORT) {
        snprintf(out->amount, sizeof out->amount, "Back spool");
    } else if (back || t->remain < 0) {
        snprintf(out->amount, sizeof out->amount, "--");
    } else {
        snprintf(out->amount, sizeof out->amount, "%d%%", t->remain);
    }
}

/* ---- warnings ---- */

void printer_alert_note(const printer_alert_t *alerts, size_t n, printer_alert_note_t *out)
{
    *out = (printer_alert_note_t){};
    size_t warnings = 0;
    for (size_t i = 0; i < n; i++) {
        warnings += alerts[i].sev != HMS_COMMON;
    }
    size_t count = warnings > 0 ? warnings : n;
    out->notice = warnings == 0;
    if (count == 1) {
        (void)hms_title(&alerts[0], out->text, sizeof out->text);   /* the worst is first */
    } else if (count > 1) {
        snprintf(out->text, sizeof out->text, "%u %s", (unsigned)count, out->notice ? "notices" : "warnings");
    }
}

int printer_alert_find(const printer_alert_t *alerts, size_t n, const printer_alert_t *wanted)
{
    for (size_t i = 0; i < n; i++) {
        if (alerts[i].is_error == wanted->is_error && alerts[i].attr == wanted->attr && alerts[i].num == wanted->num) {
            return (int)i;
        }
    }
    return -1;
}
