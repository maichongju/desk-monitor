/* The Wi-Fi password, a smaller screen of Settings: of a listed network, or with a name to type for one that hides it. What
 * was typed stays while the network answers, so a wrong password can be corrected, and is wiped when the screen closes. It
 * is never logged. */
#include "settings_blocks.h"

#include <stdio.h>
#include <string.h>

#include "keyboard.h"
#include "settings_view.h"
#include "text.h"
#include "text_field.h"

constexpr int KEYBOARD_Y = 81;          /* all from the top of the grid */
constexpr int MESSAGE_Y = 44;
constexpr int MESSAGE_GAP = 24;
constexpr int BESIDE_MESSAGE_W = 760;   /* the password, or both fields */

static struct {
    wifi_t      *wifi;
    bool         hidden;                /* there is a name to type */
    bool         in_name, joining, reveal;
    char         ssid[HAL_WIFI_SSID_MAX + 1];
    char         pass[HAL_WIFI_PASS_MAX + 1];
    text_field_t name_field, pass_field;
    lv_obj_t    *message;
    keyboard_t   board;
} wj;

/* ---- what shows ---- */

static void place_fields(bool message)
{
    int w = message ? BESIDE_MESSAGE_W : GRID_W, x = GRID_MARGIN;
    settings_blocks_start();
    if (wj.hidden) {
        w = (w - GRID_TILE_GAP) / 2;
        layout_rect_t name = {GRID_MARGIN, GRID_TOP, (int16_t)w, TEXT_FIELD_H};
        settings_blocks_add(name, GRID_BLOCK_RADIUS);
        text_field_set_place(&wj.name_field, name);
        x += w + GRID_TILE_GAP;
    }
    layout_rect_t pass = {(int16_t)x, GRID_TOP, (int16_t)w, TEXT_FIELD_H};
    settings_blocks_add(pass, GRID_BLOCK_RADIUS);
    text_field_set_place(&wj.pass_field, pass);
    settings_blocks_show();
}

static void show_fields(void)
{
    if (wj.hidden) {
        text_field_show(&wj.name_field, wj.ssid, false, wj.in_name && !wj.joining);
    }
    text_field_show(&wj.pass_field, wj.pass, !wj.reveal, !wj.in_name && !wj.joining);
}

static void show_message(const char *text, bool warn)
{
    text_set(wj.message, text);
    text_set_color(wj.message, warn ? STYLE_WARNING : STYLE_QUIET);
    place_fields(text[0] != '\0');
    show_fields();
}

/* ---- typing ---- */

static void on_char(char c, void *user)
{
    (void)user;
    if (wj.joining) {
        return;   /* the keys do nothing until the network has answered */
    }
    char *text = wj.in_name ? wj.ssid : wj.pass;
    size_t len = strlen(text), max = wj.in_name ? HAL_WIFI_SSID_MAX : HAL_WIFI_PASS_MAX;
    if (len < max) {
        text[len] = c;
        text[len + 1] = '\0';
    }
    show_message("", false);
}

static void on_back(void *user)
{
    (void)user;
    if (wj.joining) {
        return;
    }
    char *text = wj.in_name ? wj.ssid : wj.pass;
    size_t len = strlen(text);
    if (len > 0) {
        text[len - 1] = '\0';
    }
    show_message("", false);
}

/* The check key: from the name on to the password, then join. A hidden network may be open; a listed one was tapped because
 * it needs a password. */
static void on_go(void *user)
{
    (void)user;
    size_t len = strlen(wj.pass);
    if (wj.joining) {
        return;
    }
    if (wj.hidden && (wj.in_name || wj.ssid[0] == '\0')) {
        wj.in_name = wj.ssid[0] == '\0';
        show_fields();
    } else if (len == 0 && !wj.hidden) {
        return;
    } else if (len > 0 && len < SETTINGS_VIEW_PASS_MIN) {
        show_message("A password has 8 to 63 characters", false);
    } else if (wifi_join(wj.wifi, wj.ssid, wj.pass)) {
        wj.joining = true;
        show_message("Connecting...", false);
    }
}

static void field_clicked(lv_event_t *e)
{
    if (wj.hidden && !wj.joining) {
        wj.in_name = lv_event_get_user_data(e) != nullptr;
        show_fields();
    }
}

static void eye_clicked(lv_event_t *e)
{
    (void)e;
    wj.reveal = !wj.reveal;
    show_fields();
}

/* ---- the screen ---- */

static void refresh(void)
{
    if (!wj.joining) {
        return;
    }
    settings_wifi_join_t now = settings_view_wifi_join(&wj.wifi->st, wj.ssid);
    if (now.connected) {
        settings_screen_close();
    } else if (now.over) {
        wj.joining = false;
        show_message(now.text, now.warn);
    }
}

static void closed(void)
{
    text_field_forget(&wj.pass_field);
    memset(wj.pass, 0, sizeof wj.pass);
    wj.joining = false;
}

void settings_wifi_join_open(wifi_t *wifi, const char *ssid)
{
    static const settings_screen_t SCREEN = {.refresh = refresh, .closed = closed};
    char name[HAL_WIFI_SSID_MAX + 1];   /* `ssid` may be in a list that a scan replaces */
    snprintf(name, sizeof name, "%s", ssid != nullptr ? ssid : "");
    lv_obj_t *page = settings_screen_open(ssid != nullptr ? wj.ssid : "Another network", &SCREEN);
    wj.wifi = wifi;
    wj.hidden = wj.in_name = ssid == nullptr;
    wj.reveal = false;
    memcpy(wj.ssid, name, sizeof wj.ssid);
    settings_screen_note(nullptr);      /* the name in the bar is this one now */
    layout_rect_t at = {GRID_MARGIN, GRID_TOP, GRID_W, TEXT_FIELD_H};
    if (wj.hidden) {
        text_field_create(&wj.name_field, page, at, ICON_WIFI, "Name of the network", false);
        lv_obj_add_event_cb(wj.name_field.box, field_clicked, LV_EVENT_CLICKED, &wj);
    }
    text_field_create(&wj.pass_field, page, at, ICON_LOCK, wj.hidden ? "Password, if it has one" : nullptr, true);
    lv_obj_add_event_cb(wj.pass_field.box, field_clicked, LV_EVENT_CLICKED, nullptr);
    lv_obj_add_event_cb(wj.pass_field.eye, eye_clicked, LV_EVENT_CLICKED, nullptr);
    wj.message = text_at(page, GRID_MARGIN + BESIDE_MESSAGE_W + MESSAGE_GAP, GRID_TOP + MESSAGE_Y, LV_TEXT_ALIGN_LEFT, STYLE_BODY,
                         STYLE_QUIET);
    keyboard_build(&wj.board, page, GRID_MARGIN, GRID_TOP + KEYBOARD_Y,
                   &(keyboard_cfg_t){.on_char = on_char, .on_back = on_back, .on_go = on_go});
    show_message("", false);
}
