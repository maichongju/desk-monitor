#include "shell.h"

#include <stdio.h>
#include <string.h>

#include "clockfmt.h"
#include "pages.h"
#include "records.h"
#include "settings_page.h"
#include "theme.h"
#include "layout.h"
#ifdef DASH_DEV_BUILD
#include "system/devstats.h"
#endif

#define SHELL_PAGE_COUNT PAGE_COUNT   /* Home, System, Stocks, Weather; see pages.h */

/* Geometry for the 1280x452 landscape screen (design.md, top bar). */
#define TAP           48          /* icon tap area, at least 48 px */
#define DOT_D         7           /* the mockups' css .dots */
#define DOT_GAP       8
#define DOT_ACTIVE_W  22          /* the current page is a wider pill */
#define SHADE_H        196        /* the pull-down shade (the shade mockup) */
#define SHADE_ROW_Y    60         /* the brightness row inside the shade */
#define SHADE_ROW_H    80
#define SHADE_SNAP_MS  180
#define SHADE_HIDE_MS  8000       /* it closes itself this long after the last touch */
#define SHADE_OPEN_PCT 40         /* released past this much of the way down, it opens */
#define SHADE_CLOSE_PCT 60        /* an open shade released below this much closes */
#define GEAR_D         72
#define KNOB_D         30
#define TRACK_H        10

static struct {
    settings_t *settings;
    const store_t *store;
    lv_obj_t   *tv;
    lv_obj_t   *tiles[SHELL_PAGE_COUNT];
    lv_obj_t   *dots[SHELL_PAGE_COUNT];
    lv_obj_t   *bar, *dots_box;
    lv_obj_t   *back_btn, *title, *clock, *note;
    char        note_text[40];          /* shell_bar_note(): shown while note_page is on screen */
    int         note_page;
    bool        note_warn;
    bool        bar_busy;               /* Settings, a sub-page or an edit mode has the left of the bar */
    lv_obj_t   *shade, *shade_body, *slider, *pct, *gear_dot;
    lv_obj_t   *scrim;              /* full-screen dimmer and tap catcher under the shade, up while it is out */
    int         shown;              /* how many pixels of the shade are on screen, 0 to SHADE_H */
    bool        open;               /* where it is heading or resting */
    bool        dragging;
    int         drag_y0, drag_base;
    lv_obj_t   *settings_screen;
    lv_obj_t   *dim;
    lv_timer_t *shade_timer;
    int         hour, minute;       /* -1 until the first time record */
    int         page;
#ifdef DASH_DEV_BUILD
    lv_obj_t   *dev;                /* developer readout at the right of the bar: frames, slowest frame, free memory */
    uint16_t    dev_version;
    bool        dev_have;
#endif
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

static void shade_set(int shown)
{
    shown = shown < 0 ? 0 : (shown > SHADE_H ? SHADE_H : shown);
    ui.shown = shown;
    lv_obj_set_hidden(ui.shade, shown == 0);
    lv_obj_set_hidden(ui.scrim, shown == 0);
    lv_obj_set_y(ui.shade, shown - SHADE_H);
    lv_obj_set_style_bg_opa(ui.scrim, (lv_opa_t)(shown * 217 / SHADE_H), 0);   /* the page behind drops to about 15 percent */
    /* The row fades in between 15 and 75 percent of the pull. */
    int f = (shown * 100 / SHADE_H - 15) * 255 / 60;
    lv_obj_set_style_opa(ui.shade_body, (lv_opa_t)(f < 0 ? 0 : (f > 255 ? 255 : f)), 0);
}

static void shade_anim_cb(void *var, int32_t v)
{
    (void)var;
    shade_set(v);
}

/* Slides the shade to open or closed from wherever it is. */
static void shade_arm(void);
static void shade_snap(bool open)
{
    ui.open = open;
    lv_anim_delete(&ui, shade_anim_cb);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, &ui);
    lv_anim_set_exec_cb(&a, shade_anim_cb);
    lv_anim_set_values(&a, ui.shown, open ? SHADE_H : 0);
    lv_anim_set_duration(&a, SHADE_SNAP_MS);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_start(&a);
    if (open) {
        shade_arm();
    }
}

static void shade_hide_cb(lv_timer_t *t)
{
    (void)t;
    ui.shade_timer = NULL;   /* repeat count 1: LVGL deletes the timer itself */
    if (!ui.dragging) {
        shade_snap(false);
    }
}

static void shade_arm(void)
{
    if (ui.shade_timer) {
        lv_timer_reset(ui.shade_timer);
        return;
    }
    ui.shade_timer = lv_timer_create(shade_hide_cb, SHADE_HIDE_MS, NULL);
    lv_timer_set_repeat_count(ui.shade_timer, 1);
}

void shell_show_shade(bool on)
{
    lv_anim_delete(&ui, shade_anim_cb);
    ui.open = on;
    shade_set(on ? SHADE_H : 0);
    if (on) {
        shade_arm();
    } else if (ui.shade_timer) {
        lv_timer_delete(ui.shade_timer);
        ui.shade_timer = NULL;
    }
}

/* Dragging the top bar pulls the shade down; dragging the shade (or the bar while it is out) pushes it back up. */
static void pull_event(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    lv_point_t p;
    if (code == LV_EVENT_PRESSED) {
        lv_indev_get_point(lv_indev_active(), &p);
        lv_anim_delete(&ui, shade_anim_cb);
        ui.dragging = true;
        ui.drag_y0 = p.y;
        ui.drag_base = ui.shown;
    } else if (code == LV_EVENT_PRESSING && ui.dragging) {
        lv_indev_get_point(lv_indev_active(), &p);
        shade_set(ui.drag_base + p.y - ui.drag_y0);
        shade_arm();
    } else if ((code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) && ui.dragging) {
        ui.dragging = false;
        int pct = ui.shown * 100 / SHADE_H;
        shade_snap(ui.drag_base == 0 ? pct > SHADE_OPEN_PCT : pct >= SHADE_CLOSE_PCT);
    }
}

/* A tap on the dimmed page closes the shade. */
static void scrim_clicked(lv_event_t *e)
{
    (void)e;
    shade_snap(false);
}

static void slider_changed(lv_event_t *e)
{
    (void)e;
    settings_set(ui.settings, "disp.bright", lv_slider_get_value(ui.slider), now_ms());
    shade_arm();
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
    }
}

/* ---- pages ---- */

static void update_note(void)
{
    if (ui.note == nullptr) {
        return;
    }
    bool show = ui.note_text[0] != '\0' && ui.page == ui.note_page && !ui.bar_busy;
    lv_obj_set_hidden(ui.note, !show);
    if (show) {
        lv_label_set_text(ui.note, ui.note_text);
        lv_obj_set_style_text_color(ui.note, ui.note_warn ? COL_WARN : lv_color_hex(0x8E96B0), 0);
    }
}

void shell_bar_note(int page, const char *text, bool warn)
{
    if (page == ui.note_page && warn == ui.note_warn && strcmp(text, ui.note_text) == 0) {
        return;
    }
    ui.note_page = page;
    ui.note_warn = warn;
    snprintf(ui.note_text, sizeof ui.note_text, "%s", text);
    update_note();
}

static void update_dots(void)
{
    int x = 0;
    for (int i = 0; i < SHELL_PAGE_COUNT; i++) {
        int w = i == ui.page ? DOT_ACTIVE_W : DOT_D;
        lv_obj_set_size(ui.dots[i], w, DOT_D);
        lv_obj_set_x(ui.dots[i], x);
        lv_obj_set_style_bg_color(ui.dots[i], i == ui.page ? COL_TEXT : COL_FAINT, 0);
        x += w + DOT_GAP;
    }
    update_note();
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

/* ---- settings screen (settings_page.c) ---- */

static void (*sub_back)(void);   /* the back arrow's action while a page's sub-page is open; nullptr = leave Settings */

static void set_bar_mode(bool in_settings)
{
    ui.bar_busy = in_settings;
    update_note();
    if (in_settings) {
        lv_obj_set_hidden(ui.dots_box, true);
        lv_obj_set_hidden(ui.back_btn, false);
        lv_obj_set_hidden(ui.title, false);
    } else {
        lv_obj_set_hidden(ui.dots_box, false);
        lv_obj_set_hidden(ui.back_btn, true);
        lv_obj_set_hidden(ui.title, true);
    }
}

void shell_show_settings(bool on)
{
    if (on) {
        settings_page_open();
        lv_obj_set_hidden(ui.settings_screen, false);
    } else {
        lv_obj_set_hidden(ui.settings_screen, true);
    }
    set_bar_mode(on);
}

static void gear_clicked(lv_event_t *e)
{
    (void)e;
    shade_snap(false);
    shell_show_settings(true);
}

static void back_clicked(lv_event_t *e)
{
    (void)e;
    if (sub_back != nullptr) {
        sub_back();
    } else {
        shell_show_settings(false);
    }
}

void shell_bar_subpage(const char *title, shell_back_fn_t back)
{
    sub_back = back;
    lv_label_set_text(ui.title, back != nullptr ? title : "Settings");
    set_bar_mode(back != nullptr);
    if (back != nullptr) {
        lv_obj_set_scrollable(ui.tv, false);
    } else {
        lv_obj_set_scrollable(ui.tv, true);
    }
}

lv_obj_t *shell_bar_takeover(bool on)
{
    ui.bar_busy = on;
    update_note();
    lv_obj_set_hidden(ui.dots_box, on);
    lv_obj_set_scrollable(ui.tv, !on);
    return ui.bar;
}

/* ---- build ---- */

static lv_obj_t *icon_button(lv_obj_t *parent, lv_event_cb_t cb)
{
    lv_obj_t *b = plain(parent);
    lv_obj_set_size(b, TAP, LAYOUT_BAR_H);
    lv_obj_set_clickable(b, true);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
    return b;
}

static void build_bar(lv_obj_t *parent)
{
    lv_obj_t *bar = plain(parent);
    lv_obj_set_size(bar, LAYOUT_SCREEN_W, LAYOUT_BAR_H);
    lv_obj_set_pos(bar, 0, 0);
    ui.bar = bar;

    /* Page dots, left. */
    int dots_w = DOT_ACTIVE_W + (SHELL_PAGE_COUNT - 1) * (DOT_D + DOT_GAP);
    ui.dots_box = plain(bar);
    lv_obj_set_size(ui.dots_box, dots_w, LAYOUT_BAR_H);
    lv_obj_set_pos(ui.dots_box, LAYOUT_MARGIN, 0);
    for (int i = 0; i < SHELL_PAGE_COUNT; i++) {
        ui.dots[i] = plain(ui.dots_box);
        lv_obj_set_y(ui.dots[i], (LAYOUT_BAR_H - DOT_D) / 2);
        lv_obj_set_style_radius(ui.dots[i], 4, 0);
        lv_obj_set_style_bg_opa(ui.dots[i], LV_OPA_COVER, 0);
    }

    /* A page's note, after the dots with the mockup's 26 px bar gap (hidden until a page sets one). */
    ui.note = label(bar, FONT_LABEL, lv_color_hex(0x8E96B0), "");
    lv_obj_align(ui.note, LV_ALIGN_LEFT_MID, LAYOUT_MARGIN + dots_w + 26, 0);
    lv_obj_set_hidden(ui.note, true);

    /* Back arrow and title, shown instead of the dots while Settings is open. */
    ui.back_btn = icon_button(bar, back_clicked);
    lv_obj_set_pos(ui.back_btn, 12, 0);
    lv_obj_center(label(ui.back_btn, FONT_TEXT, COL_TEXT, LV_SYMBOL_LEFT));
    ui.title = label(bar, FONT_TEXT, COL_TEXT, "Settings");
    lv_obj_align(ui.title, LV_ALIGN_LEFT_MID, 72, 0);

    /* Clock, centre. */
    ui.clock = label(bar, FONT_TEXT, COL_TEXT, "--:--");
    lv_obj_align(ui.clock, LV_ALIGN_CENTER, 0, 0);

#ifdef DASH_DEV_BUILD
    /* Developer builds only: the numbers worth glancing at while using any page. */
    ui.dev = label(bar, FONT_LABEL, COL_DIM, "");
    lv_obj_align(ui.dev, LV_ALIGN_RIGHT_MID, -LAYOUT_MARGIN, 0);
#endif

    /* A drag down from the bar pulls the shade out (brightness and the gear live there). */
    lv_obj_add_event_cb(bar, pull_event, LV_EVENT_ALL, NULL);

    set_bar_mode(false);
}

static void build_pages(lv_obj_t *parent)
{
    ui.tv = lv_tileview_create(parent);
    lv_obj_set_size(ui.tv, LAYOUT_SCREEN_W, LAYOUT_SCREEN_H);   /* behind the top bar, so a page background runs up to the top */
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
    ui.settings_screen = settings_page_build(parent, ui.settings);
    lv_obj_set_hidden(ui.settings_screen, true);
}

static void build_scrim(lv_obj_t *parent)
{
    ui.scrim = plain(parent);
    lv_obj_set_size(ui.scrim, LAYOUT_SCREEN_W, LAYOUT_SCREEN_H);
    lv_obj_set_pos(ui.scrim, 0, 0);
    lv_obj_set_style_bg_color(ui.scrim, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(ui.scrim, LV_OPA_TRANSP, 0);
    lv_obj_set_clickable(ui.scrim, true);
    lv_obj_add_event_cb(ui.scrim, scrim_clicked, LV_EVENT_CLICKED, NULL);
    lv_obj_set_hidden(ui.scrim, true);
}

static void build_shade(lv_obj_t *parent)
{
    ui.shade = plain(parent);
    lv_obj_set_size(ui.shade, LAYOUT_SCREEN_W, SHADE_H);
    lv_obj_set_pos(ui.shade, 0, -SHADE_H);
    lv_obj_set_style_bg_color(ui.shade, COL_PANEL, 0);
    lv_obj_set_style_bg_opa(ui.shade, LV_OPA_COVER, 0);
    lv_obj_set_clickable(ui.shade, true);
    lv_obj_add_event_cb(ui.shade, pull_event, LV_EVENT_ALL, NULL);

    ui.shade_body = plain(ui.shade);
    lv_obj_set_size(ui.shade_body, LAYOUT_SCREEN_W, SHADE_H);
    lv_obj_set_pos(ui.shade_body, 0, 0);
    lv_obj_set_clickable(ui.shade_body, false);

    const int cy = SHADE_ROW_Y + SHADE_ROW_H / 2;
    int gear_x = LAYOUT_SCREEN_W - LAYOUT_MARGIN - GEAR_D;

    /* Dim sun, slider, bright sun, value, gear: left to right, as in the mockup. */
    lv_obj_t *lo = lv_image_create(ui.shade_body);
    lv_image_set_src(lo, icons_20[ICON_SUNUV]);
    lv_obj_set_style_image_recolor(lo, COL_DIM, 0);
    lv_obj_set_style_image_recolor_opa(lo, LV_OPA_COVER, 0);
    lv_obj_set_pos(lo, LAYOUT_MARGIN, cy - 10);

    int pct_w = 68, hi_x = gear_x - 14 - 22 - pct_w - 22 - 24;
    int sl_x = LAYOUT_MARGIN + 20 + 22;
    ui.slider = lv_slider_create(ui.shade_body);
    /* The knob hangs half its width past each end of the track, so the track is pulled in to keep the gap to the suns. */
    lv_obj_set_size(ui.slider, hi_x - 22 - sl_x - KNOB_D, TRACK_H);
    lv_obj_set_pos(ui.slider, sl_x + KNOB_D / 2, cy - TRACK_H / 2);
    lv_obj_set_ext_click_area(ui.slider, 24);
    lv_slider_set_range(ui.slider, 5, 100);
    lv_slider_set_value(ui.slider, ui.settings->v.brightness, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(ui.slider, COL_LINE, LV_PART_MAIN);
    lv_obj_set_style_bg_color(ui.slider, COL_ACCENT, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(ui.slider, COL_TEXT, LV_PART_KNOB);
    lv_obj_set_style_pad_all(ui.slider, (KNOB_D - TRACK_H) / 2, LV_PART_KNOB);
    lv_obj_add_event_cb(ui.slider, slider_changed, LV_EVENT_VALUE_CHANGED, NULL);

    lv_obj_t *hi = lv_image_create(ui.shade_body);
    lv_image_set_src(hi, icons_24[ICON_SUNUV]);
    lv_obj_set_style_image_recolor(hi, COL_TEXT, 0);
    lv_obj_set_style_image_recolor_opa(hi, LV_OPA_COVER, 0);
    lv_obj_set_pos(hi, hi_x, cy - 12);

    ui.pct = label(ui.shade_body, FONT_TEXT, COL_TEXT, "");
    lv_label_set_text_fmt(ui.pct, "%d%%", (int)ui.settings->v.brightness);
    lv_obj_set_width(ui.pct, pct_w);
    lv_obj_set_style_text_align(ui.pct, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_pos(ui.pct, hi_x + 24 + 22, cy - 15);

    /* The gear: a round button, with the small coral dot when Settings has something to explain. */
    lv_obj_t *gear = plain(ui.shade_body);
    lv_obj_set_size(gear, GEAR_D, GEAR_D);
    lv_obj_set_pos(gear, gear_x, cy - GEAR_D / 2);
    lv_obj_set_style_radius(gear, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(gear, COL_TRACK, 0);
    lv_obj_set_style_bg_opa(gear, LV_OPA_COVER, 0);
    lv_obj_set_clickable(gear, true);
    lv_obj_add_event_cb(gear, gear_clicked, LV_EVENT_CLICKED, NULL);
    lv_obj_t *gi = lv_image_create(gear);
    lv_image_set_src(gi, icons_24[ICON_GEAR]);
    lv_image_set_scale(gi, 341);   /* the 24 px glyph drawn at 32 px */
    lv_obj_set_style_image_recolor(gi, COL_TEXT, 0);
    lv_obj_set_style_image_recolor_opa(gi, LV_OPA_COVER, 0);
    lv_obj_center(gi);
    lv_obj_set_clickable(gi, false);
    ui.gear_dot = plain(gear);
    lv_obj_set_size(ui.gear_dot, 9, 9);
    lv_obj_align(ui.gear_dot, LV_ALIGN_CENTER, 17, -17);   /* by the glyph's top right corner, as the old bar had it */
    lv_obj_set_style_radius(ui.gear_dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(ui.gear_dot, COL_HOT, 0);
    lv_obj_set_style_bg_opa(ui.gear_dot, LV_OPA_COVER, 0);
    lv_obj_set_clickable(ui.gear_dot, false);
    lv_obj_set_hidden(ui.gear_dot, true);

    /* The grip: a small cue that the shade can be pushed back up. */
    lv_obj_t *grip = plain(ui.shade_body);
    lv_obj_set_size(grip, 76, 6);
    lv_obj_set_pos(grip, (LAYOUT_SCREEN_W - 76) / 2, SHADE_H - 22);
    lv_obj_set_style_radius(grip, 3, 0);
    lv_obj_set_style_bg_color(grip, COL_FAINT, 0);
    lv_obj_set_style_bg_opa(grip, LV_OPA_COVER, 0);
    lv_obj_set_clickable(grip, false);

    lv_obj_set_hidden(ui.shade, true);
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
    build_scrim(parent);    /* above the pages and Settings, under the shade */
    build_shade(parent);
    build_bar(parent);      /* last, so its dots and clock stay on top of the shade */

    /* The dimming overlay stands in for the backlight: it sits on the top layer, passes touches. */
    ui.dim = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(ui.dim);
    lv_obj_set_size(ui.dim, LAYOUT_SCREEN_W, LAYOUT_SCREEN_H);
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

#ifdef DASH_DEV_BUILD
/* "60 fps   3 ms   4.2 MB"; the memory part is left out where it is not measured (the simulator). */
static void refresh_dev(uint32_t now)
{
    store_info_t info;
    if (!store_info(ui.store, STORE_DEV, now, &info) || info.src == SRC_NONE) {
        return;
    }
    if (ui.dev_have && info.version == ui.dev_version) {
        return;
    }
    static dev_rec_t rec;   /* about 400 bytes; keep it off the UI task's stack */
    if (!store_read(ui.store, STORE_DEV, &rec, sizeof rec, now, &info)) {
        return;
    }
    ui.dev_have = true;
    ui.dev_version = info.version;

    char s[48];
    int n = snprintf(s, sizeof s, "%u fps   %u ms", (unsigned)rec.fps, (unsigned)(rec.frame_max_us / 1000));
    if (rec.heap_free > 0) {
        unsigned tenths = (unsigned)((uint64_t)rec.heap_free * 10 / (1024 * 1024));
        snprintf(s + n, sizeof s - (size_t)n, "   %u.%u MB", tenths / 10, tenths % 10);
    }
    lv_label_set_text(ui.dev, s);
}
#endif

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
    lv_obj_set_hidden(ui.gear_dot, !pages_attention(now_ms));
#ifdef DASH_DEV_BUILD
    refresh_dev(now_ms);
#endif
}
