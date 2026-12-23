#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "printer/printer_view.h"

static bool same(const char *got, const char *want)
{
    if (strcmp(got, want) != 0) {
        printf("got \"%s\", want \"%s\"\n", got, want);
        return false;
    }
    return true;
}

static void load(printer_tray_t *t, const char *type, const char *name, int remain)
{
    *t = (printer_tray_t){.present = true, .remain = (int8_t)remain};
    snprintf(t->type, sizeof t->type, "%s", type);
    snprintf(t->name, sizeof t->name, "%s", name);
}

static printer_rec_t printing(void)
{
    printer_rec_t r;
    printer_rec_init(&r);
    r.state = PRINTER_RUNNING;
    r.percent = 37;
    r.remaining_min = 83;
    r.layer = 112;
    r.total_layers = 300;
    return r;
}

/* ---- which screen ---- */

static void test_state(void)
{
    printer_view_input_t in = {};
    assert(printer_view_state(&in) == PRINTER_VIEW_LOADING);
    in.waited_ms = PRINTER_VIEW_WAIT_MS;
    assert(printer_view_state(&in) == PRINTER_VIEW_NO_REPORT);
    in.wifi_lost = true;
    assert(printer_view_state(&in) == PRINTER_VIEW_NO_WIFI);
    in.heard = true;
    in.freshness = REC_FRESH;
    assert(printer_view_state(&in) == PRINTER_VIEW_LIVE);
    in.freshness = REC_STALE;
    assert(printer_view_state(&in) == PRINTER_VIEW_OFFLINE);

    in = (printer_view_input_t){.have_link = true, .heard = true, .freshness = REC_FRESH};
    const struct {
        printer_link_state_t link;
        printer_view_state_t view, saved, lost;   /* usually, just after a sign-in, without Wi-Fi */
    } rows[] = {
        {PRINTER_LINK_OFF, PRINTER_VIEW_NOT_SET_UP, PRINTER_VIEW_FINDING, PRINTER_VIEW_NOT_SET_UP},
        {PRINTER_LINK_REFUSED, PRINTER_VIEW_SIGN_IN, PRINTER_VIEW_FINDING, PRINTER_VIEW_SIGN_IN},
        {PRINTER_LINK_FINDING, PRINTER_VIEW_FINDING, PRINTER_VIEW_FINDING, PRINTER_VIEW_FINDING},
        {PRINTER_LINK_CHOOSE, PRINTER_VIEW_CHOOSE, PRINTER_VIEW_CHOOSE, PRINTER_VIEW_CHOOSE},
        {PRINTER_LINK_NO_PRINTER, PRINTER_VIEW_NONE, PRINTER_VIEW_NONE, PRINTER_VIEW_NONE},
        {PRINTER_LINK_UNREACHABLE, PRINTER_VIEW_NO_ANSWER, PRINTER_VIEW_NO_ANSWER, PRINTER_VIEW_NO_WIFI},
        {PRINTER_LINK_DOWN, PRINTER_VIEW_LIVE, PRINTER_VIEW_LIVE, PRINTER_VIEW_LIVE},
        {PRINTER_LINK_CONNECTING, PRINTER_VIEW_LIVE, PRINTER_VIEW_LIVE, PRINTER_VIEW_LIVE},
        {PRINTER_LINK_ONLINE, PRINTER_VIEW_LIVE, PRINTER_VIEW_LIVE, PRINTER_VIEW_LIVE},
    };
    for (size_t i = 0; i < sizeof rows / sizeof rows[0]; i++) {
        in.link = rows[i].link;
        in.just_saved = in.wifi_lost = false;
        assert(printer_view_state(&in) == rows[i].view);
        in.just_saved = true;
        assert(printer_view_state(&in) == rows[i].saved);
        in.just_saved = false;
        in.wifi_lost = true;
        assert(printer_view_state(&in) == rows[i].lost);
    }
}

static void test_message(void)
{
    for (int s = PRINTER_VIEW_LOADING; s <= PRINTER_VIEW_SIGN_IN; s++) {
        printer_message_t m = {};
        bool blocks = printer_view_has_report((printer_view_state_t)s) || s == PRINTER_VIEW_LOADING || s == PRINTER_VIEW_CHOOSE;
        assert(printer_view_message((printer_view_state_t)s, &m) == !blocks);
        assert(blocks || (m.sentence != nullptr && m.hint != nullptr));
    }
    printer_message_t m;
    assert(printer_view_message(PRINTER_VIEW_NOT_SET_UP, &m) && same(m.button, "Set up printer"));
    assert(printer_view_message(PRINTER_VIEW_SIGN_IN, &m) && same(m.button, "Sign in"));
    assert(printer_view_message(PRINTER_VIEW_NONE, &m) && same(m.button, "Try again"));
    assert(printer_view_message(PRINTER_VIEW_FINDING, &m) && m.button == nullptr);
}

static void test_setup_words(void)
{
    static const printer_setup_ended_t ENDED[] = {PRINTER_SETUP_ENDED_CLOSED, PRINTER_SETUP_ENDED_TIME, PRINTER_SETUP_ENDED_TRIES};
    static const char *const SAID[] = {"It is closed", "Time is up", "Wrong number"};
    for (int i = 0; i < 3; i++) {
        printer_message_t m;
        printer_setup_message(ENDED[i], &m);
        assert(same(m.sentence, SAID[i]) && m.hint != nullptr && same(m.button, "Start again"));
    }
    char b[24];
    printer_valid_note(b, sizeof b, 581);
    assert(same(b, "Valid for 9:41"));
    printer_valid_note(b, sizeof b, 600);
    assert(same(b, "Valid for 10:00"));
    printer_valid_note(b, sizeof b, 5);
    assert(same(b, "Valid for 0:05"));

    printer_view_input_t in = {};
    assert(printer_view_waits(&in));
    in = (printer_view_input_t){.have_link = true, .link = PRINTER_LINK_FINDING};
    assert(!printer_view_waits(&in));
    in.link = PRINTER_LINK_CONNECTING;
    assert(printer_view_waits(&in));
}

static void heard(uint32_t minutes, bool lost, const char *want)
{
    char b[40];
    printer_heard_note(b, sizeof b, minutes * 60'000, lost);
    assert(same(b, want));
}

static void test_heard(void)
{
    heard(0, false, "Last heard just now");
    heard(2, false, "Last heard 2 min ago");
    heard(125, false, "Last heard 2 h ago");
    heard(24 * 60, false, "Last heard 1 day ago");
    heard(50 * 60, false, "Last heard 2 days ago");
    heard(35, true, "No Wi-Fi, 35 min");
    heard(0, true, "No Wi-Fi");
}

/* ---- the progress block ---- */

static void progress(const printer_rec_t *r, printer_view_state_t s, printer_look_t look, bool ring, const char *over,
                     const char *word, const char *under)
{
    printer_progress_t p;
    printer_progress(r, s, "Done at 19:11", &p);
    assert(p.look == look && p.ring == ring);
    assert(same(p.over, over) && same(p.word, word) && same(p.under, under));
}

static void test_progress(void)
{
    constexpr printer_view_state_t LIVE = PRINTER_VIEW_LIVE;
    printer_rec_t r = printing();
    progress(&r, LIVE, PRINTER_LOOK_NORMAL, true, "Time left", "1h 23m", "Done at 19:11");
    progress(&r, PRINTER_VIEW_OFFLINE, PRINTER_LOOK_NORMAL, false, "Printer", "Offline", "Fills in by itself when it is back");
    r.stage = 4;
    progress(&r, LIVE, PRINTER_LOOK_NORMAL, true, "Time left", "1h 23m", "Changing filament");
    r.stage = 999;   /* a step this software does not know */
    progress(&r, LIVE, PRINTER_LOOK_NORMAL, true, "Time left", "1h 23m", "Done at 19:11");
    r.remaining_min = -1;
    progress(&r, LIVE, PRINTER_LOOK_NORMAL, true, "Time left", "--", "Done at 19:11");

    /* getting ready: a state of its own, or running without a layer */
    r = printing();
    r.state = PRINTER_PREPARE;
    progress(&r, LIVE, PRINTER_LOOK_NORMAL, true, "Getting ready", "Starting", "Preparing the print");
    r.stage = 2;
    progress(&r, LIVE, PRINTER_LOOK_NORMAL, true, "Getting ready", "Starting", "Heating the bed");
    r.state = PRINTER_RUNNING;
    r.layer = 0;
    r.percent = 0;
    progress(&r, LIVE, PRINTER_LOOK_NORMAL, true, "Getting ready", "Starting", "Heating the bed");

    /* paused: the step says why, else the warning, else what to do */
    r = printing();
    r.state = PRINTER_PAUSED;
    r.stage = 6;
    progress(&r, LIVE, PRINTER_LOOK_PAUSED, true, "1h 23m left", "Paused", "Filament ran out, load a new spool");
    r.stage = -1;
    r.remaining_min = -1;
    progress(&r, LIVE, PRINTER_LOOK_PAUSED, true, "Print", "Paused", "Resume it on the printer");
    r.hms_count = 1;
    r.hms[0] = (printer_hms_t){0x03001A00, 0x00020002};
    progress(&r, LIVE, PRINTER_LOOK_PAUSED, true, "Print", "Paused", "Nozzle clogged");

    r.state = PRINTER_FAILED;
    progress(&r, LIVE, PRINTER_LOOK_FAILED, true, "Stopped at layer 112", "Failed", "Nozzle clogged");
    r.error = 0x0300'4006;
    progress(&r, LIVE, PRINTER_LOOK_FAILED, true, "Stopped at layer 112", "Failed", "Error 0300-4006");
    r.error = 0;
    r.hms_count = 0;
    r.layer = -1;
    progress(&r, LIVE, PRINTER_LOOK_FAILED, true, "Print", "Failed", "Look at the printer");

    r.state = PRINTER_FINISHED;
    progress(&r, LIVE, PRINTER_LOOK_DONE, true, "Print finished", "Done", "300 layers");
    r.total_layers = -1;
    progress(&r, LIVE, PRINTER_LOOK_DONE, true, "Print finished", "Done", "");
    r.state = PRINTER_IDLE;
    progress(&r, LIVE, PRINTER_LOOK_NORMAL, false, "Nothing printing", "Ready", "Printer is on and connected");
    r.state = PRINTER_STATE_UNKNOWN;
    progress(&r, LIVE, PRINTER_LOOK_NORMAL, false, "Printer", "--", "Waiting for it to say what it does");
}

static void layer_line(const printer_rec_t *r, const char *want)
{
    char b[32];
    printer_layer_line(b, sizeof b, r);
    assert(same(b, want));
}

static void test_picture(void)
{
    printer_rec_t r = printing();
    layer_line(&r, "Layer 112 of 300");
    assert(!printer_picture_dim(&r, PRINTER_VIEW_LIVE) && printer_picture_dim(&r, PRINTER_VIEW_OFFLINE));
    r.total_layers = -1;
    layer_line(&r, "Layer 112");
    r.layer = -1;
    layer_line(&r, "Layer --");
    r.state = PRINTER_PREPARE;
    layer_line(&r, "New print");
    r.state = PRINTER_FINISHED;
    layer_line(&r, "Last print");
    assert(!printer_picture_dim(&r, PRINTER_VIEW_LIVE));
    r.state = PRINTER_FAILED;
    layer_line(&r, "Last print");
    r.layer = 40;
    layer_line(&r, "Layer 40");
    assert(printer_picture_dim(&r, PRINTER_VIEW_LIVE));
    r.state = PRINTER_IDLE;
    layer_line(&r, "Last print");
    assert(printer_picture_dim(&r, PRINTER_VIEW_LIVE));
}

static void test_target(void)
{
    char b[16];
    printer_target_words(b, sizeof b, 220);
    assert(same(b, "to 220\xC2\xB0"));
    printer_target_words(b, sizeof b, 0);
    assert(same(b, "off"));
    printer_target_words(b, sizeof b, PRINTER_NONE);
    assert(same(b, ""));
}

static void test_heat(void)
{
    const printer_heat_t S = PRINTER_HEAT_COLD, H = PRINTER_HEAT_HEATING, HOT = PRINTER_HEAT_HOT, C = PRINTER_HEAT_COOLING;
    /* a warm-up, and the target reached */
    assert(printer_heat(142, 220, PRINTER_NOZZLE_COLD, S) == H);
    assert(printer_heat(218, 220, PRINTER_NOZZLE_COLD, H) == H && printer_heat(219, 220, PRINTER_NOZZLE_COLD, H) == HOT);
    /* swinging around the target changes nothing */
    for (int now = 217; now <= 225; now++) {
        assert(printer_heat(now, 220, PRINTER_NOZZLE_COLD, HOT) == HOT);
    }
    assert(printer_heat(216, 220, PRINTER_NOZZLE_COLD, S) == H);
    /* a lower target */
    assert(printer_heat(250, 220, PRINTER_NOZZLE_COLD, S) == C);
    assert(printer_heat(223, 220, PRINTER_NOZZLE_COLD, C) == C && printer_heat(222, 220, PRINTER_NOZZLE_COLD, C) == HOT);
    /* off: cooling until it is cold, never heating */
    assert(printer_heat(96, 0, PRINTER_NOZZLE_COLD, S) == C && printer_heat(51, 0, PRINTER_NOZZLE_COLD, C) == C);
    assert(printer_heat(50, 0, PRINTER_NOZZLE_COLD, C) == S && printer_heat(51, 0, PRINTER_NOZZLE_COLD, S) == S);
    assert(printer_heat(24, 0, PRINTER_NOZZLE_COLD, S) == S);
    assert(printer_heat(41, 0, PRINTER_BED_COLD, S) == C && printer_heat(35, 0, PRINTER_BED_COLD, C) == S);
    /* at a target nobody burns a finger on */
    assert(printer_heat(35, 35, PRINTER_BED_COLD, S) == S && printer_heat(60, 60, PRINTER_BED_COLD, H) == HOT);
    /* straight from one to the other */
    assert(printer_heat(200, 0, PRINTER_NOZZLE_COLD, H) == C && printer_heat(100, 220, PRINTER_NOZZLE_COLD, C) == H);
    /* not known */
    assert(printer_heat(PRINTER_NONE, 220, PRINTER_NOZZLE_COLD, H) == S);
    assert(printer_heat(96, PRINTER_NONE, PRINTER_NOZZLE_COLD, C) == S);
}

/* ---- filament ---- */

static void test_units(void)
{
    static printer_rec_t r;
    printer_unit_t u[PRINTER_UNIT_LIST_MAX];
    char name[24];
    int slot;
    r = printing();
    assert(printer_units(&r, u) == 0 && printer_unit_shown(&r, u, 0, -1) == -1);
    printer_unit_name(name, sizeof name, u, 0, -1);
    assert(same(name, ""));

    /* one AMS and the back spool */
    r.units = 0x01;
    r.humidity[0] = 24;
    load(&r.ext, "PETG", "PETG HF", -1);
    int n = printer_units(&r, u);
    assert(n == 2 && u[0].kind == PRINTER_UNIT_AMS && u[0].slots == 4 && u[0].humidity == 24 && u[0].tray == &r.tray[0]);
    assert(u[1].kind == PRINTER_UNIT_BACK && u[1].slots == 1 && u[1].humidity == -1);
    printer_unit_name(name, sizeof name, u, n, 0);
    assert(same(name, ""));
    r.tray_now = PRINTER_TRAY_EXTERNAL;
    assert(printer_unit_feeding(&r, u, n, &slot) == 1 && slot == 0);
    printer_unit_name(name, sizeof name, u, n, 1);
    assert(same(name, ""));

    /* AMS 1, 2 and 4, and the third AMS HT */
    r.units = 0x01 | 0x02 | 0x08 | 0x40;
    n = printer_units(&r, u);
    assert(n == 5 && u[2].index == 3 && u[2].tray == &r.tray[12] && u[3].kind == PRINTER_UNIT_HT && u[3].tray == &r.ht[2]);
    r.tray_now = 6;
    assert(printer_unit_feeding(&r, u, n, &slot) == 1 && slot == 2);
    printer_unit_name(name, sizeof name, u, n, 1);
    assert(same(name, "AMS 2 of 4"));
    r.tray_now = 13;
    assert(printer_unit_feeding(&r, u, n, &slot) == 2 && slot == 1);
    r.tray_now = 130;
    assert(printer_unit_feeding(&r, u, n, &slot) == 3 && slot == 0);
    printer_unit_name(name, sizeof name, u, n, 3);
    assert(same(name, "AMS HT, 4 of 4"));
    r.tray_now = 9;   /* a unit that was not reported */
    assert(printer_unit_feeding(&r, u, n, &slot) == -1 && slot == -1);

    /* between two spools the unit stays; without a print it is the first */
    r.tray_now = -1;
    assert(printer_unit_shown(&r, u, n, 2) == 2 && printer_unit_shown(&r, u, n, 9) == 0 && printer_unit_shown(&r, u, n, -1) == 0);
    r.state = PRINTER_IDLE;
    assert(printer_unit_shown(&r, u, n, 2) == 0);
    r.tray_now = 6;
    assert(printer_unit_feeding(&r, u, n, &slot) == -1);

    r.units = 0xFF;   /* the most there can be */
    assert(printer_units(&r, u) == PRINTER_UNIT_LIST_MAX);
}

static void test_overview(void)
{
    static printer_rec_t r;
    printer_tile_t t[PRINTER_TILES_MAX];
    printer_rec_init(&r);
    r.state = PRINTER_IDLE;
    r.units = 0x01;
    load(&r.ext, "PLA", "", -1);
    assert(printer_overview(&r, PRINTER_VIEW_LIVE, t) == 0);   /* one AMS: the usual blocks */
    r.units = 0x05;
    r.humidity[2] = 31;
    assert(printer_overview(&r, PRINTER_VIEW_LIVE, t) == 3);
    assert(same(t[0].name, "AMS A") && same(t[1].name, "AMS C") && same(t[2].name, "Back spool"));
    assert(t[1].humidity == 31 && t[1].slots == 4 && t[1].tray[3] == &r.tray[11] && t[2].slots == 1 && t[2].tray[0] == &r.ext);
    assert(printer_overview(&r, PRINTER_VIEW_OFFLINE, t) == 0);
    r.state = PRINTER_RUNNING;
    assert(printer_overview(&r, PRINTER_VIEW_LIVE, t) == 0);
    r.state = PRINTER_IDLE;

    r.units = 0xFF;
    r.humidity[4] = 12;
    assert(printer_overview(&r, PRINTER_VIEW_LIVE, t) == PRINTER_TILES_MAX);
    assert(same(t[4].name, "AMS HT") && t[4].slots == 4 && t[4].tray[3] == &r.ht[3] && t[4].humidity == -1);
    r.units = 0x11;
    r.ext.present = false;
    assert(printer_overview(&r, PRINTER_VIEW_LIVE, t) == 2 && t[1].slots == 1 && t[1].humidity == 12);
}

static void slot_words(const printer_tray_t *t, printer_slot_room_t room, bool back, const char *name, const char *amount,
                       bool low)
{
    printer_slot_t s;
    printer_slot_words(t, room, back, &s);
    assert(same(s.name, name) && same(s.amount, amount) && s.low == low);
}

static void test_slots(void)
{
    printer_tray_t t = {.remain = -1};
    slot_words(&t, PRINTER_SLOT_USUAL, false, "Empty", "--", false);
    slot_words(&t, PRINTER_SLOT_SHORT, false, "None", "--", false);
    load(&t, "PLA", "PLA Basic", 85);
    slot_words(&t, PRINTER_SLOT_USUAL, false, "PLA", "85%", false);
    slot_words(&t, PRINTER_SLOT_ALONE, false, "PLA Basic", "85%", false);
    t.remain = PRINTER_LOW_PERCENT;
    slot_words(&t, PRINTER_SLOT_USUAL, false, "PLA, low", "10%", true);
    slot_words(&t, PRINTER_SLOT_SHORT, false, "PLA", "10%", true);
    t.remain = 0;
    slot_words(&t, PRINTER_SLOT_ALONE, false, "PLA Basic, low", "0%", true);
    t.remain = -1;
    slot_words(&t, PRINTER_SLOT_USUAL, false, "PLA", "--", false);
    slot_words(&t, PRINTER_SLOT_ALONE, true, "PLA Basic", "Back spool", false);
    slot_words(&t, PRINTER_SLOT_SHORT, true, "PLA", "--", false);
    load(&t, "", "", -1);
    slot_words(&t, PRINTER_SLOT_ALONE, false, "--", "--", false);
}

/* ---- warnings ---- */

static void test_alert_note(void)
{
    const printer_alert_t clog = hms_describe(0x03001A00, 0x00020002), notice = hms_describe(0x05000200, 0x0003000A),
                          runout = hms_describe(0x07002200, 0x00020001);
    printer_alert_note_t note;
    printer_alert_note(nullptr, 0, &note);
    assert(same(note.text, ""));
    const printer_alert_t one[] = {clog, notice};
    printer_alert_note(one, 2, &note);
    assert(same(note.text, "Nozzle clogged") && !note.notice);
    const printer_alert_t two[] = {clog, runout, notice};
    printer_alert_note(two, 3, &note);
    assert(same(note.text, "2 warnings") && !note.notice);
    const printer_alert_t quiet[] = {notice, notice};
    printer_alert_note(quiet, 1, &note);
    assert(same(note.text, "Main board notice") && note.notice);
    printer_alert_note(quiet, 2, &note);
    assert(same(note.text, "2 notices") && note.notice);

    assert(printer_alert_find(two, 3, &runout) == 1 && printer_alert_find(one, 2, &runout) == -1);
    assert(printer_alert_find(nullptr, 0, &clog) == -1);
}

int main(void)
{
    test_state();
    test_message();
    test_setup_words();
    test_heard();
    test_progress();
    test_picture();
    test_target();
    test_heat();
    test_units();
    test_overview();
    test_slots();
    test_alert_note();
    printf("test_printer_view OK\n");
    return 0;
}
