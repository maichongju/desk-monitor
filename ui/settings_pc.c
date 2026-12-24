/* PC, a category of Settings: the paired PC, and the screen with the number that pairs one. The window behind that number
 * closes with the screen. */
#include "settings_blocks.h"

#include <stdio.h>
#include <string.h>

#include "code_steps.h"
#include "printer/printer_view.h"
#include "settings_view.h"
#include "state_view.h"
#include "text.h"

/* The pairing screen, from the edges of its block. */
constexpr int LEFT = 31;
constexpr int STEP_Y[] = {27, 135};
constexpr int COMMAND_Y = 111;       /* baselines */
constexpr int CODE_Y = 275;
constexpr int VALID_Y = 331;
constexpr int BUTTON_BOTTOM = 27;

static struct {
    pairing_t      *pairing;
    const pclink_t *link;
    uint32_t        revision;        /* on screen */
    bool            connected;
    bool            asking;          /* whether to remove the PC */
    lv_obj_t       *page, *valid;    /* while the screen is open and shows a number */
    char            code[PAIRING_CODE_LEN + 1];
    char            host[64];
} pc;

void settings_page_set_pairing(pairing_t *pairing, const pclink_t *link)
{
    pc.pairing = pairing;
    pc.link = link;
}

void settings_page_set_agent_host(const char *host)
{
    snprintf(pc.host, sizeof pc.host, "%s", host != nullptr ? host : "");
}

static bool connected(void)
{
    return pc.link != nullptr && pclink_full_access(pc.link);
}

bool settings_pc_code_shown(void)
{
    return pc.pairing != nullptr && pairing_is_open(pc.pairing);
}

/* ---- the pairing screen ---- */

static void show(void);

static void cancel_clicked(lv_event_t *e)
{
    (void)e;
    settings_screen_close();
}

static void again_clicked(lv_event_t *e)
{
    (void)e;
    (void)pairing_open(pc.pairing);
    show();
}

static void refresh_valid(void)
{
    char text[24];
    printer_valid_note(text, sizeof text, pairing_seconds_left(pc.pairing));
    text_set(pc.valid, text);
}

static void show_window(void)
{
    constexpr layout_rect_t AT = GRID_PAGE;
    int x = AT.x + LEFT, words_x = x + CODE_STEPS_WORDS_X;
    code_steps_add(pc.page, x, AT.y + STEP_Y[0], "1", "On the PC, open a command window and run");
    char command[sizeof pc.host + 40] = "pc-agent pair";
    if (pc.host[0] != '\0') {
        snprintf(command, sizeof command, "pc-agent pair --url ws://%s/ws", pc.host);
    }
    text_place(text_create(pc.page, STYLE_TITLE, STYLE_TEXT, command), words_x, AT.y + COMMAND_Y, LV_TEXT_ALIGN_LEFT);
    code_steps_add(pc.page, x, AT.y + STEP_Y[1], "2", "Type this number there");
    code_steps_code(pc.page, words_x, AT.y + CODE_Y, pc.code);
    pc.valid = text_at(pc.page, x, AT.y + VALID_Y, LV_TEXT_ALIGN_LEFT, STYLE_BODY, STYLE_QUIET);
    refresh_valid();
    lv_obj_t *cancel = controls_button(pc.page, CONTROLS_NORMAL, CONTROLS_NO_ICON, "Cancel");
    lv_obj_set_pos(cancel, AT.x + AT.w - LEFT, AT.y + AT.h - BUTTON_BOTTOM - GRID_BUTTON_H);
    lv_obj_set_style_translate_x(cancel, lv_pct(-100), 0);   /* it ends there */
    lv_obj_add_event_cb(cancel, cancel_clicked, LV_EVENT_CLICKED, nullptr);
}

static void show_over(void)
{
    printer_message_t message;
    settings_view_pairing_over(pc.pairing->ended, &message);
    (void)state_view_message(pc.page, &(state_view_message_t){.at = GRID_PAGE, .sentence = message.sentence, .hint = message.hint,
                                                              .button = message.button, .icon = -1, .on_click = again_clicked});
}

/* The number, or why it does not count any more. */
static void show(void)
{
    lv_obj_clean(pc.page);
    settings_blocks_start();
    settings_blocks_add(GRID_PAGE, GRID_BLOCK_RADIUS);
    settings_blocks_show();
    snprintf(pc.code, sizeof pc.code, "%s", pairing_code(pc.pairing));
    if (pc.code[0] != '\0') {
        show_window();
    } else {
        show_over();
    }
}

static void screen_refresh(void)
{
    if (strcmp(pairing_code(pc.pairing), pc.code) == 0) {   /* asking for the code closes a window whose time is up */
        if (pc.code[0] != '\0') {
            refresh_valid();
        }
    } else if (!pairing_is_open(pc.pairing) && pc.pairing->ended == PAIRING_ENDED_PAIRED) {
        settings_screen_close();
    } else {
        show();
    }
}

static void screen_closed(void)
{
    pairing_close(pc.pairing);
    pc.code[0] = '\0';
}

static void open_screen(void)
{
    static const settings_screen_t SCREEN = {.refresh = screen_refresh, .closed = screen_closed};
    pc.page = settings_screen_open("Pair a PC", &SCREEN);
    show();
}

/* ---- the pane ---- */

static void pair_clicked(lv_event_t *e)
{
    (void)e;
    (void)pairing_open(pc.pairing);
    open_screen();
}

static void ask(bool on)
{
    pc.asking = on;
    settings_pane_redraw();
}

static void remove_clicked(lv_event_t *e)
{
    (void)e;
    ask(true);
}

static void keep_clicked(lv_event_t *e)
{
    (void)e;
    ask(false);
}

static void sure_clicked(lv_event_t *e)
{
    (void)e;
    pairing_forget(pc.pairing);
    ask(false);
}

static void build(lv_obj_t *pane)
{
    if (pc.pairing == nullptr) {
        return;
    }
    pc.revision = pc.pairing->revision;
    pc.connected = connected();
    if (!pairing_paired(pc.pairing)) {
        lv_obj_t *row = settings_row(pane, "No PC paired", "Readings work without this. A paired PC can also change settings");
        (void)settings_button(row, CONTROLS_MAIN_ROW, CONTROLS_NO_ICON, "Pair a PC", pair_clicked);
        return;
    }
    const char *name = pairing_pc(pc.pairing)[0] != '\0' ? pairing_pc(pc.pairing) : "PC";
    if (pc.asking) {
        char question[PAIRING_PC_MAX + 16];
        snprintf(question, sizeof question, "Remove %s?", name);
        settings_ask_row(pane, question, "It can no longer change settings", "Remove", keep_clicked, sure_clicked);
    } else {
        lv_obj_t *row = settings_row(pane, name, "Sends system readings and can change settings");
        (void)settings_value(row, pc.connected ? "Connected" : "Not connected");
        (void)settings_button(row, CONTROLS_DANGER, CONTROLS_NO_ICON, "Remove", remove_clicked);
    }
    (void)settings_button(settings_row(pane, "Pair another PC", nullptr), CONTROLS_NORMAL, CONTROLS_NO_ICON,
                          "Show code", pair_clicked);
}

static void enter(void)
{
    if (pc.pairing != nullptr && pairing_is_open(pc.pairing)) {   /* the host opened it */
        open_screen();
    }
}

static void leave(void)
{
    pc.asking = false;
}

static void refresh(void)
{
    if (pc.pairing != nullptr && (pc.pairing->revision != pc.revision || connected() != pc.connected)) {
        settings_pane_redraw();
    }
}

const settings_pane_t SETTINGS_PANE_PC = {.build = build, .enter = enter, .leave = leave, .refresh = refresh};
