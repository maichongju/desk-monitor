#include "shell.h"

#include <stdio.h>
#include <string.h>

#include "clockfmt.h"
#include "pages.h"
#include "records.h"
#include "theme.h"

/* Geometry for the 1280x452 landscape screen (design.md, top bar). */
#define SCR_W         1280
#define SCR_H         452
#define BAR_H         40
#define TAP           48          /* icon tap area, at least 48 px */
#define DOT_D         12
#define DOT_GAP       14
#define POPUP_W       440
#define POPUP_H       64
#define POPUP_HIDE_MS 3000
#define ROW_H         64

static const char *TIME_FMT_NAMES[] = {"Auto", "24 h", "12 h"};

static struct {
    settings_t *settings;
    const store_t *store;
    lv_obj_t   *tv;
    lv_obj_t   *tiles[SHELL_PAGE_COUNT];
    lv_obj_t   *dots[SHELL_PAGE_COUNT];
    lv_obj_t   *dots_box;
    lv_obj_t   *back_btn, *title, *clock, *sun_btn, *gear_btn, *gear_dot;
    lv_obj_t   *popup, *slider, *pct;
    lv_obj_t   *settings_screen, *fmt_value;
    lv_obj_t   *dim;
    lv_timer_t *popup_timer;
    int         hour, minute;       /* -1 until the first time record */
    int         page;
} ui = {.hour = -1, .minute = -1};

static uint32_t now_ms(void)
{
    return lv_tick_get();
}

static lv_obj_t *label(lv_obj_t *parent, const lv_font_t *font, lv_color_t color, const char *text)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_label_set_text(l, text);
    return l;
}

/* A transparent, borderless container. */
static lv_obj_t *plain(lv_obj_t *parent)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_scrollable(o, false);
    return o;
}

/* ---- clock text ---- */

static void refresh_clock(void)
{
    char buf[16], suf[4], text[24];
    /* Auto follows the country of the location; there is no location yet, so Auto is 24 hour. */
    bool use24 = ui.settings->v.time_fmt != TIME_FMT_12H;
    clockfmt_time(buf, sizeof buf, suf, sizeof suf, ui.hour, ui.minute, use24);
    snprintf(text, sizeof text, suf[0] ? "%s %s" : "%s", buf, suf);
    lv_label_set_text(ui.clock, text);
}

/* ---- brightness ---- */

static void refresh_dim(void)
{
    /* 100 percent = no overlay; the lowest setting (5 percent) still stays readable. */
    int b = ui.settings->v.brightness;
    lv_obj_set_style_bg_opa(ui.dim, (lv_opa_t)((100 - b) * 255 * 9 / 1000), 0);
}

static void popup_hide_cb(lv_timer_t *t)
{
    (void)t;
    ui.popup_timer = NULL;   /* repeat count 1: LVGL deletes the timer itself */
    lv_obj_set_hidden(ui.popup, true);
}

static void popup_arm(void)
{
    if (ui.popup_timer) {
        lv_timer_reset(ui.popup_timer);
        return;
    }
    ui.popup_timer = lv_timer_create(popup_hide_cb, POPUP_HIDE_MS, NULL);
    lv_timer_set_repeat_count(ui.popup_timer, 1);
}

void shell_show_brightness(bool on)
{
    if (on) {
        lv_obj_set_hidden(ui.popup, false);
        popup_arm();
    } else {
        lv_obj_set_hidden(ui.popup, true);
        if (ui.popup_timer) {
            lv_timer_delete(ui.popup_timer);
            ui.popup_timer = NULL;
        }
    }
}

static void sun_clicked(lv_event_t *e)
{
    (void)e;
    shell_show_brightness(lv_obj_is_hidden(ui.popup));
}

static void slider_changed(lv_event_t *e)
{
    (void)e;
    settings_set(ui.settings, "disp.bright", lv_slider_get_value(ui.slider), now_ms());
    popup_arm();
}

/* ---- settings listener: any editor (touch now, web page and agent later) lands here ---- */

static void on_setting(const char *key, void *user)
{
    (void)user;
    if (!strcmp(key, "disp.bright")) {
        refresh_dim();
        lv_slider_set_value(ui.slider, ui.settings->v.brightness, LV_ANIM_OFF);
        lv_label_set_text_fmt(ui.pct, "%d%%", (int)ui.settings->v.brightness);
    } else if (!strcmp(key, "time.fmt")) {
        refresh_clock();
        lv_label_set_text(ui.fmt_value, TIME_FMT_NAMES[ui.settings->v.time_fmt]);
    }
}

/* ---- pages ---- */

static void update_dots(void)
{
    for (int i = 0; i < SHELL_PAGE_COUNT; i++) {
        lv_obj_set_style_bg_color(ui.dots[i], i == ui.page ? COL_TEXT : COL_TRACK, 0);
    }
}

static void tile_changed(lv_event_t *e)
{
    (void)e;
    lv_obj_t *active = lv_tileview_get_tile_active(ui.tv);
    for (int i = 0; i < SHELL_PAGE_COUNT; i++) {
        if (ui.tiles[i] == active) {
            ui.page = i;
        }
    }
    update_dots();
}

void shell_show_page(int index)
{
    if (index < 0 || index >= SHELL_PAGE_COUNT) {
        return;
    }
    lv_tileview_set_tile_by_index(ui.tv, (uint32_t)index, 0, LV_ANIM_OFF);
    ui.page = index;
    update_dots();
}

/* ---- settings screen (placeholder with one real row: time format) ---- */

static void set_bar_mode(bool in_settings)
{
    if (in_settings) {
        lv_obj_set_hidden(ui.dots_box, true);
        lv_obj_set_hidden(ui.gear_btn, true);
        lv_obj_set_hidden(ui.back_btn, false);
        lv_obj_set_hidden(ui.title, false);
    } else {
        lv_obj_set_hidden(ui.dots_box, false);
        lv_obj_set_hidden(ui.gear_btn, false);
        lv_obj_set_hidden(ui.back_btn, true);
        lv_obj_set_hidden(ui.title, true);
    }
}

void shell_show_settings(bool on)
{
    if (on) {
        lv_obj_set_hidden(ui.settings_screen, false);
    } else {
        lv_obj_set_hidden(ui.settings_screen, true);
    }
    set_bar_mode(on);
}

static void gear_clicked(lv_event_t *e)
{
    (void)e;
    shell_show_brightness(false);
    shell_show_settings(true);
}

static void back_clicked(lv_event_t *e)
{
    (void)e;
    shell_show_settings(false);
}

static void fmt_clicked(lv_event_t *e)
{
    (void)e;
    int next = (ui.settings->v.time_fmt + 1) % 3;
    settings_set(ui.settings, "time.fmt", next, now_ms());
}

/* ---- build ---- */

static lv_obj_t *icon_button(lv_obj_t *parent, lv_event_cb_t cb)
{
    lv_obj_t *b = plain(parent);
    lv_obj_set_size(b, TAP, BAR_H);
    lv_obj_set_clickable(b, true);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
    return b;
}

static void build_bar(lv_obj_t *parent)
{
    lv_obj_t *bar = plain(parent);
    lv_obj_set_size(bar, SCR_W, BAR_H);
    lv_obj_set_pos(bar, 0, 0);

    /* Page dots, left. */
    int dots_w = SHELL_PAGE_COUNT * DOT_D + (SHELL_PAGE_COUNT - 1) * DOT_GAP;
    ui.dots_box = plain(bar);
    lv_obj_set_size(ui.dots_box, dots_w, BAR_H);
    lv_obj_set_pos(ui.dots_box, 24, 0);
    for (int i = 0; i < SHELL_PAGE_COUNT; i++) {
        ui.dots[i] = plain(ui.dots_box);
        lv_obj_set_size(ui.dots[i], DOT_D, DOT_D);
        lv_obj_set_pos(ui.dots[i], i * (DOT_D + DOT_GAP), (BAR_H - DOT_D) / 2);
        lv_obj_set_style_radius(ui.dots[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(ui.dots[i], LV_OPA_COVER, 0);
    }

    /* Back arrow and title, shown instead of the dots while Settings is open. */
    ui.back_btn = icon_button(bar, back_clicked);
    lv_obj_set_pos(ui.back_btn, 12, 0);
    lv_obj_center(label(ui.back_btn, FONT_TEXT, COL_TEXT, LV_SYMBOL_LEFT));
    ui.title = label(bar, FONT_TEXT, COL_TEXT, "Settings");
    lv_obj_align(ui.title, LV_ALIGN_LEFT_MID, 72, 0);

    /* Clock, centre. */
    ui.clock = label(bar, FONT_TEXT, COL_TEXT, "--:--");
    lv_obj_align(ui.clock, LV_ALIGN_CENTER, 0, 0);

    /* Right: gear, then sun. */
    ui.gear_btn = icon_button(bar, gear_clicked);
    lv_obj_set_pos(ui.gear_btn, SCR_W - 12 - TAP, 0);
    lv_obj_center(label(ui.gear_btn, FONT_TEXT, COL_TEXT, LV_SYMBOL_SETTINGS));
    /* Small coral dot: something Settings can explain (stale or missing data). */
    ui.gear_dot = plain(ui.gear_btn);
    lv_obj_set_size(ui.gear_dot, 9, 9);
    lv_obj_align(ui.gear_dot, LV_ALIGN_CENTER, 12, -12);
    lv_obj_set_style_radius(ui.gear_dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(ui.gear_dot, COL_HOT, 0);
    lv_obj_set_style_bg_opa(ui.gear_dot, LV_OPA_COVER, 0);
    lv_obj_set_clickable(ui.gear_dot, false);
    lv_obj_set_hidden(ui.gear_dot, true);

    ui.sun_btn = icon_button(bar, sun_clicked);
    lv_obj_set_pos(ui.sun_btn, SCR_W - 12 - TAP - TAP - 8, 0);
    /* Placeholder sun: a ring. The real icon comes with the icon font. */
    lv_obj_t *sun = plain(ui.sun_btn);
    lv_obj_set_size(sun, 20, 20);
    lv_obj_center(sun);
    lv_obj_set_style_radius(sun, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(sun, 3, 0);
    lv_obj_set_style_border_color(sun, COL_TEXT, 0);
    lv_obj_set_style_border_opa(sun, LV_OPA_COVER, 0);
    lv_obj_set_clickable(sun, false);

    set_bar_mode(false);
}

static void build_pages(lv_obj_t *parent)
{
    ui.tv = lv_tileview_create(parent);
    lv_obj_set_size(ui.tv, SCR_W, SCR_H);   /* behind the top bar, so a page background runs up to the top */
    lv_obj_set_pos(ui.tv, 0, 0);
    lv_obj_set_style_bg_opa(ui.tv, LV_OPA_TRANSP, 0);
    lv_obj_set_scrollbar_mode(ui.tv, LV_SCROLLBAR_MODE_OFF);

    for (int i = 0; i < SHELL_PAGE_COUNT; i++) {
        lv_dir_t dir = (i > 0 ? LV_DIR_LEFT : 0) | (i < SHELL_PAGE_COUNT - 1 ? LV_DIR_RIGHT : 0);
        ui.tiles[i] = lv_tileview_add_tile(ui.tv, (uint8_t)i, 0, dir);
        page_build((page_id_t)i, ui.tiles[i]);
    }
    lv_obj_add_event_cb(ui.tv, tile_changed, LV_EVENT_VALUE_CHANGED, NULL);
}

static void build_settings(lv_obj_t *parent)
{
    ui.settings_screen = plain(parent);
    lv_obj_set_size(ui.settings_screen, SCR_W, SCR_H - BAR_H);
    lv_obj_set_pos(ui.settings_screen, 0, BAR_H);
    lv_obj_set_style_bg_color(ui.settings_screen, COL_BG, 0);
    lv_obj_set_style_bg_opa(ui.settings_screen, LV_OPA_COVER, 0);

    /* One row: Time format. Tap to cycle Auto, 24 h, 12 h. */
    lv_obj_t *row = plain(ui.settings_screen);
    lv_obj_set_size(row, 760, ROW_H);
    lv_obj_set_pos(row, 40, 16);
    lv_obj_set_style_bg_color(row, COL_PANEL, 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(row, 12, 0);
    lv_obj_set_clickable(row, true);
    lv_obj_add_event_cb(row, fmt_clicked, LV_EVENT_CLICKED, NULL);
    lv_obj_t *name = label(row, FONT_TEXT, COL_TEXT, "Time format");
    lv_obj_align(name, LV_ALIGN_LEFT_MID, 24, 0);
    ui.fmt_value = label(row, FONT_LABEL, COL_DIM, TIME_FMT_NAMES[ui.settings->v.time_fmt]);
    lv_obj_align(ui.fmt_value, LV_ALIGN_RIGHT_MID, -24, 0);

    lv_obj_t *note = label(ui.settings_screen, FONT_LABEL, COL_DIM,
                           "Placeholder. The real categories come with the settings milestone.");
    lv_obj_set_pos(note, 40, 16 + ROW_H + 16);
    lv_obj_set_hidden(ui.settings_screen, true);
}

static void build_popup(lv_obj_t *parent)
{
    ui.popup = plain(parent);
    lv_obj_set_size(ui.popup, POPUP_W, POPUP_H);
    lv_obj_set_pos(ui.popup, SCR_W - 12 - TAP - TAP - 8 + TAP / 2 - POPUP_W + 40, BAR_H + 4);
    lv_obj_set_style_bg_color(ui.popup, COL_PANEL, 0);
    lv_obj_set_style_bg_opa(ui.popup, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(ui.popup, 12, 0);

    ui.slider = lv_slider_create(ui.popup);
    lv_obj_set_size(ui.slider, 290, 10);
    lv_obj_align(ui.slider, LV_ALIGN_LEFT_MID, 28, 0);
    lv_slider_set_range(ui.slider, 5, 100);
    lv_slider_set_value(ui.slider, ui.settings->v.brightness, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(ui.slider, COL_TRACK, LV_PART_MAIN);
    lv_obj_set_style_bg_color(ui.slider, COL_ACCENT, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(ui.slider, COL_TEXT, LV_PART_KNOB);
    lv_obj_set_style_pad_all(ui.slider, 8, LV_PART_KNOB);
    lv_obj_add_event_cb(ui.slider, slider_changed, LV_EVENT_VALUE_CHANGED, NULL);

    ui.pct = label(ui.popup, FONT_TEXT, COL_TEXT, "");
    lv_label_set_text_fmt(ui.pct, "%d%%", (int)ui.settings->v.brightness);
    lv_obj_align(ui.pct, LV_ALIGN_RIGHT_MID, -24, 0);
    lv_obj_set_hidden(ui.popup, true);
}

void shell_init(lv_obj_t *parent, settings_t *settings, const store_t *store)
{
    ui.settings = settings;
    ui.store = store;
    pages_init(settings);
    lv_obj_set_style_bg_color(parent, COL_BG, 0);
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, 0);
    lv_obj_set_scrollable(parent, false);

    build_pages(parent);
    build_settings(parent);
    build_bar(parent);      /* after the pages so the bar stays on top */
    build_popup(parent);

    /* The dimming overlay stands in for the backlight: it sits on the top layer, passes touches. */
    ui.dim = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(ui.dim);
    lv_obj_set_size(ui.dim, SCR_W, SCR_H);
    lv_obj_set_style_bg_color(ui.dim, lv_color_black(), 0);
    lv_obj_set_clickable(ui.dim, false);

    settings_subscribe(settings, on_setting, NULL);
    refresh_dim();
    refresh_clock();
    update_dots();
}

static void set_time(int hour, int minute)
{
    if (hour == ui.hour && minute == ui.minute) {
        return;
    }
    ui.hour = hour;
    ui.minute = minute;
    refresh_clock();
}

int shell_page(void)
{
    return ui.page;
}

void shell_tick(uint32_t now_ms)
{
    /* The time record is the only source of the top bar clock. Without one the bar keeps "--:--". */
    time_rec_t t;
    if (store_read(ui.store, STORE_TIME, &t, sizeof t, now_ms, nullptr)) {
        set_time(t.hour, t.minute);
    }
    for (int i = 0; i < SHELL_PAGE_COUNT; i++) {
        page_refresh((page_id_t)i, ui.store, now_ms);
    }
    lv_obj_set_hidden(ui.gear_dot, !pages_attention());
}
