#include "wifi_screen.h"

#include <stdio.h>
#include <string.h>

#include "keyboard.h"
#include "theme.h"
#include "layout.h"

/* Geometry follows the city search (ui/city_screen.c): the field, the line for a message, four rows of keys. */
#define AREA_H     412
#define BACK_W     56
#define FIELD_Y    8
#define FIELD_H    64
#define FIELD_GAP  16
#define MSG_Y      74
#define KB_Y       118
#define EYE_W      40
#define DOT        10
#define DOT_PITCH  16

#define PASS_MIN   8   /* a WPA passphrase is 8 to 63 characters */

typedef enum : uint8_t { FOCUS_NAME, FOCUS_PASS } focus_t;

typedef struct {
    lv_obj_t *box, *hint, *text, *dots, *caret, *eye;
} field_t;

static struct {
    wifi_t                  *wifi;
    wifi_screen_visibility_t on_visibility;
    lv_obj_t                *root, *msg_row, *msg_icon, *msg;
    field_t                  name, pass;
    lv_timer_t              *poll;
    keyboard_t               board;
    char                     ssid[HAL_WIFI_SSID_MAX + 1];
    char                     pass_text[HAL_WIFI_PASS_MAX + 1];
    size_t                   ssid_len, pass_len;
    focus_t                  focus;
    bool                     other, open, joining, reveal;
} ws;

/* ---- small builders (each screen keeps its own) ---- */

static lv_obj_t *box(lv_obj_t *parent, int w, int h)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_scrollable(o, false);
    lv_obj_set_clickable(o, false);
    lv_obj_set_size(o, w, h);
    return o;
}

static lv_obj_t *text(lv_obj_t *parent, const lv_font_t *font, lv_color_t color, const char *s)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_label_set_text(l, s);
    return l;
}

static lv_obj_t *icon(lv_obj_t *parent, icon_t id, int px, lv_color_t color)
{
    lv_obj_t *img = lv_image_create(parent);
    lv_image_set_src(img, px == 24 ? icons_24[id] : icons_20[id]);
    lv_obj_set_style_image_recolor(img, color, 0);
    lv_obj_set_style_image_recolor_opa(img, LV_OPA_COVER, 0);
    return img;
}

/* ---- what is on screen ---- */

static void show_message(icon_t id, const char *s, lv_color_t color)
{
    lv_image_set_src(ws.msg_icon, icons_20[id]);
    lv_obj_set_style_image_recolor(ws.msg_icon, color, 0);
    lv_label_set_text(ws.msg, s);
    lv_obj_set_style_text_color(ws.msg, color, 0);
    lv_obj_set_hidden(ws.msg_icon, false);
}

/* The network name, dim, for a listed network; nothing for a hidden one until the join says something. */
static void show_idle_message(void)
{
    lv_label_set_text(ws.msg, ws.other ? "" : ws.ssid);
    lv_obj_set_style_text_color(ws.msg, COL_DIM, 0);
    lv_obj_set_hidden(ws.msg_icon, true);
}

static void paint_field(field_t *f, focus_t which, const char *s, size_t len, bool dots)
{
    bool on = !ws.other || ws.focus == which;
    lv_obj_set_style_border_color(f->box, on ? COL_COOL : COL_LINE, 0);
    lv_obj_set_hidden(f->hint, len > 0);
    lv_obj_set_hidden(f->caret, !on);
    if (dots) {
        lv_obj_set_hidden(f->text, true);
        lv_obj_set_hidden(f->dots, false);
        lv_obj_clean(f->dots);
        size_t shown = len < 28 ? len : 28;   /* the last ones, as far as the field is wide */
        for (size_t i = 0; i < shown; i++) {
            lv_obj_t *d = box(f->dots, DOT, DOT);
            lv_obj_set_style_radius(d, DOT / 2, 0);
            lv_obj_set_style_bg_color(d, COL_TEXT, 0);
            lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
        }
    } else {
        lv_obj_set_hidden(f->dots, true);
        lv_obj_set_hidden(f->text, false);
        lv_label_set_text(f->text, s);
    }
}

static void paint(void)
{
    paint_field(&ws.pass, FOCUS_PASS, ws.pass_text, ws.pass_len, !ws.reveal);
    lv_image_set_src(ws.pass.eye, ws.reveal ? icons_24[ICON_EYEX] : icons_24[ICON_EYE]);
    if (ws.other) {
        paint_field(&ws.name, FOCUS_NAME, ws.ssid, ws.ssid_len, false);
    }
}

static void set_busy(bool busy)
{
    ws.joining = busy;
    keyboard_set_busy(&ws.board, busy);
}

/* ---- keys ---- */

static void on_char(char c, void *user)
{
    (void)user;
    if (ws.other && ws.focus == FOCUS_NAME) {
        if (ws.ssid_len < HAL_WIFI_SSID_MAX) {
            ws.ssid[ws.ssid_len++] = c;
            ws.ssid[ws.ssid_len] = '\0';
        }
    } else if (ws.pass_len < HAL_WIFI_PASS_MAX) {
        ws.pass_text[ws.pass_len++] = c;
        ws.pass_text[ws.pass_len] = '\0';
    }
    show_idle_message();
    paint();
}

static void on_back(void *user)
{
    (void)user;
    if (ws.other && ws.focus == FOCUS_NAME) {
        if (ws.ssid_len > 0) {
            ws.ssid[--ws.ssid_len] = '\0';
        }
    } else if (ws.pass_len > 0) {
        ws.pass_text[--ws.pass_len] = '\0';
    }
    show_idle_message();
    paint();
}

static void on_go(void *user)
{
    (void)user;
    if (ws.other && ws.focus == FOCUS_NAME) {
        if (ws.ssid_len > 0) {   /* the check key moves on to the password, like Enter in a form */
            ws.focus = FOCUS_PASS;
            paint();
        }
        return;
    }
    /* A hidden network may be open, so an empty password is allowed there; a listed network was chosen
     * because it needs one. */
    if (ws.pass_len == 0 && !ws.other) {
        return;
    }
    if (ws.pass_len > 0 && ws.pass_len < PASS_MIN) {
        show_message(ICON_INFO, "A password has 8 to 63 characters.", COL_DIM);
        return;
    }
    if (ws.other && ws.ssid_len == 0) {
        ws.focus = FOCUS_NAME;
        paint();
        return;
    }
    if (ws.wifi != nullptr && wifi_join(ws.wifi, ws.ssid, ws.pass_text)) {
        set_busy(true);
        show_message(ICON_RELOAD, "Connecting...", COL_DIM);
    }
}

static void build_keyboard(lv_obj_t *parent)
{
    keyboard_cfg_t cfg = {.key_font = FONT_TEXT, .small_font = FONT_LABEL, .text = COL_TEXT,
                          .dim = COL_DIM, .before_space = ',', .after_space = '.', .shift_labels = true,
                          .on_char = on_char, .on_back = on_back, .on_go = on_go};
    keyboard_build(&ws.board, parent, LAYOUT_MARGIN, KB_Y, &cfg);
}

/* ---- the join in progress ---- */

static void poll_cb(lv_timer_t *t)
{
    (void)t;
    if (!ws.open || !ws.joining || ws.wifi == nullptr) {
        return;
    }
    const hal_wifi_status_t *st = &ws.wifi->st;
    if (strcmp(st->ssid, ws.ssid) != 0) {
        return;
    }
    switch (st->state) {
    case HAL_WIFI_CONNECTED:
        wifi_screen_close();
        break;
    case HAL_WIFI_FAILED_AUTH:
        set_busy(false);
        show_message(ICON_INFO, "Wrong password", COL_HOT);
        break;
    case HAL_WIFI_FAILED_NOT_FOUND:
        set_busy(false);
        show_message(ICON_INFO, "Network not found", COL_HOT);
        break;
    default:
        break;
    }
}

/* ---- screen ---- */

static void back_clicked(lv_event_t *e)
{
    (void)e;
    wifi_screen_close();
}

static void field_clicked(lv_event_t *e)
{
    focus_t which = (focus_t)(uintptr_t)lv_event_get_user_data(e);
    if (ws.other && !ws.joining) {
        ws.focus = which;
        paint();
    }
}

static void eye_clicked(lv_event_t *e)
{
    (void)e;
    ws.reveal = !ws.reveal;
    paint();
}

/* A field: a leading icon, then the hint or the text (or dots) and a caret, a line under it. */
static void build_field(field_t *f, lv_obj_t *parent, int x, int w, icon_t lead, const char *hint, focus_t which,
                        bool with_eye)
{
    f->box = box(parent, w, FIELD_H);
    lv_obj_set_pos(f->box, x, FIELD_Y);
    lv_obj_set_style_border_side(f->box, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_width(f->box, 2, 0);
    lv_obj_set_style_border_opa(f->box, LV_OPA_COVER, 0);
    lv_obj_set_flex_flow(f->box, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(f->box, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(f->box, 14, 0);
    lv_obj_set_clickable(f->box, true);
    lv_obj_add_event_cb(f->box, field_clicked, LV_EVENT_CLICKED, (void *)(uintptr_t)which);

    (void)icon(f->box, lead, 24, COL_DIM);
    f->hint = text(f->box, FONT_TEXT, COL_FAINT, hint);
    f->text = text(f->box, FONT_TEXT, COL_TEXT, "");
    f->dots = box(f->box, LV_SIZE_CONTENT, DOT);
    lv_obj_set_flex_flow(f->dots, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(f->dots, DOT_PITCH - DOT, 0);
    f->caret = box(f->box, 2, 30);
    lv_obj_set_style_bg_color(f->caret, COL_COOL, 0);
    lv_obj_set_style_bg_opa(f->caret, LV_OPA_COVER, 0);
    lv_obj_set_style_margin_left(f->caret, -12, 0);
    f->eye = nullptr;
    if (with_eye) {   /* pinned to the right end of the field */
        lv_obj_t *hit = box(f->box, EYE_W, FIELD_H);
        lv_obj_set_floating(hit, true);
        lv_obj_align(hit, LV_ALIGN_RIGHT_MID, 0, 0);
        lv_obj_set_clickable(hit, true);
        lv_obj_add_event_cb(hit, eye_clicked, LV_EVENT_CLICKED, NULL);
        f->eye = icon(hit, ICON_EYE, 24, COL_DIM);
        lv_obj_center(f->eye);
    }
}

void wifi_screen_build(lv_obj_t *parent, wifi_t *wifi, wifi_screen_visibility_t on_visibility)
{
    ws.wifi = wifi;
    ws.on_visibility = on_visibility;
    ws.root = box(parent, LAYOUT_SCREEN_W, AREA_H);
    lv_obj_set_pos(ws.root, 0, 0);
    lv_obj_set_clickable(ws.root, true);   /* swallows taps so nothing behind it reacts */

    lv_obj_t *back = box(ws.root, BACK_W, FIELD_H);
    lv_obj_set_pos(back, LAYOUT_MARGIN - 12, FIELD_Y);
    lv_obj_set_clickable(back, true);
    lv_obj_add_event_cb(back, back_clicked, LV_EVENT_CLICKED, NULL);
    lv_obj_center(icon(back, ICON_BACK, 24, COL_DIM));

    /* Both fields are built; a listed network shows only the password one, full width. */
    int field_x = LAYOUT_MARGIN - 12 + BACK_W + 4;
    int span = KEYBOARD_WIDTH + LAYOUT_MARGIN - field_x;
    int half = (span - FIELD_GAP) / 2;
    build_field(&ws.name, ws.root, field_x, half, ICON_WIFI, "Network name", FOCUS_NAME, false);
    build_field(&ws.pass, ws.root, field_x, span, ICON_LOCK, "Password", FOCUS_PASS, true);

    ws.msg_row = box(ws.root, KEYBOARD_WIDTH, 40);
    lv_obj_set_pos(ws.msg_row, LAYOUT_MARGIN, MSG_Y);
    lv_obj_set_flex_flow(ws.msg_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(ws.msg_row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(ws.msg_row, 10, 0);
    ws.msg_icon = icon(ws.msg_row, ICON_INFO, 20, COL_DIM);
    ws.msg = text(ws.msg_row, FONT_LABEL, COL_DIM, "");
    lv_label_set_long_mode(ws.msg, LV_LABEL_LONG_DOT);
    lv_obj_set_width(ws.msg, 900);

    build_keyboard(ws.root);
    ws.poll = lv_timer_create(poll_cb, 100, NULL);
    lv_timer_pause(ws.poll);
    lv_obj_set_hidden(ws.root, true);
}

void wifi_screen_set_wifi(wifi_t *wifi)
{
    ws.wifi = wifi;
}

static void reset(const char *ssid)
{
    ws.other = ssid == nullptr;
    snprintf(ws.ssid, sizeof ws.ssid, "%s", ssid ? ssid : "");
    ws.ssid_len = strlen(ws.ssid);
    ws.pass_text[0] = '\0';
    ws.pass_len = 0;
    ws.reveal = false;
    ws.focus = ws.other ? FOCUS_NAME : FOCUS_PASS;
    keyboard_reset(&ws.board);
    keyboard_set_shift(&ws.board, false);   /* passwords and names are case sensitive: no automatic capital */
    set_busy(false);
    lv_obj_set_hidden(ws.name.box, !ws.other);
    int field_x = LAYOUT_MARGIN - 12 + BACK_W + 4;
    int span = KEYBOARD_WIDTH + LAYOUT_MARGIN - field_x;
    int half = (span - FIELD_GAP) / 2;
    lv_obj_set_width(ws.pass.box, ws.other ? half : span);
    lv_obj_set_x(ws.pass.box, ws.other ? field_x + half + FIELD_GAP : field_x);
    show_idle_message();
    paint();
}

static void open_with(const char *ssid)
{
    if (ws.wifi == nullptr) {
        return;
    }
    reset(ssid);
    ws.open = true;
    lv_timer_resume(ws.poll);
    lv_obj_set_hidden(ws.root, false);
    if (ws.on_visibility) {
        ws.on_visibility(true);
    }
}

void wifi_screen_open(const char *ssid)
{
    open_with(ssid);
}

void wifi_screen_open_other(void)
{
    open_with(nullptr);
}

void wifi_screen_close(void)
{
    if (!ws.open) {
        return;
    }
    ws.open = false;
    lv_timer_pause(ws.poll);
    memset(ws.pass_text, 0, sizeof ws.pass_text);   /* the typed password is not kept */
    ws.pass_len = 0;
    lv_obj_set_hidden(ws.root, true);
    if (ws.on_visibility) {
        ws.on_visibility(false);
    }
}

bool wifi_screen_is_open(void)
{
    return ws.open;
}
