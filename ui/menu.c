#include "menu.h"

#include <stdio.h>

#include "block.h"
#include "clockfmt.h"
#include "controls.h"
#include "text.h"

/* The panel is GRID_MENU; everything below is measured from its top left corner. */
constexpr int PAD = 20;                  /* inside a tile */
constexpr int TILE_Y = 109;
constexpr int TILE_H = 164;
constexpr layout_rect_t FOCUS_AT = {19, TILE_Y, 580, TILE_H};
constexpr layout_rect_t OFF_AT = {613, TILE_Y, 301, TILE_H};
constexpr layout_rect_t REFRESH_AT = {928, TILE_Y, 301, TILE_H};
constexpr int TILE_BUTTON_Y = 74;
constexpr int PULL = 40;                 /* a drag this long opens the menu, or closes it upwards */
constexpr uint32_t HIDE_MS = 8000;       /* it closes this long after the last touch */
constexpr uint32_t OPEN_MS = 240;
constexpr uint32_t CLOSE_MS = 180;

typedef enum : uint8_t { AT_REST, ASKED, MOVING } motion_t;   /* ASKED: menu_frame() has to start it */

static struct {
    settings_t           *settings;
    focus_t              *focus;
    const menu_actions_t *actions;
    menu_info_t           info;
    lv_obj_t             *scrim, *panel, *slider, *percent, *dot, *time;
    lv_obj_t             *tile, *idle, *running;                    /* the Focus tile and its two faces */
    lv_obj_t             *title, *aside, *left, *pause;
    lv_obj_t             *refresh_icon, *refresh_title, *refresh_note;
    lv_timer_t           *hide_timer;
    lv_point_t            from;                                     /* where a drag started */
    bool                  dragging;
    bool                  open;          /* or opening */
    motion_t              motion;
    const hal_slide_t    *slide;
    lv_draw_buf_t        *picture;       /* the menu while it opens, the page while it closes */
    bool                  by_pictures;   /* this motion */
} mn;

/* ---- the words ---- */

static void refresh_focus(void)
{
    const focus_t *f = mn.focus;
    bool idle = f->state == FOCUS_IDLE;
    if (lv_obj_is_hidden(mn.idle) == idle) {
        lv_obj_set_hidden(mn.idle, !idle);
        lv_obj_set_hidden(mn.running, idle);
        block_set_look(mn.tile, idle ? BLOCK_MENU_TILE : BLOCK_MENU_FOCUS);
    }
    if (idle) {
        return;
    }
    char words[32] = "", time[16], half[4];
    bool paused = f->state == FOCUS_PAUSED;
    text_set(mn.title, paused ? "Focus, paused" : "Focus");
    if (paused) {
        snprintf(words, sizeof words, "of %d min", (int)f->minutes);
    } else if (f->end_minute >= 0) {
        clockfmt_time(time, sizeof time, half, sizeof half, f->end_minute / 60, f->end_minute % 60,
                      mn.settings->v.time_fmt != TIME_FMT_12H);
        snprintf(words, sizeof words, "Ends at %s%s%s", time, half[0] != '\0' ? " " : "", half);
    }
    text_set(mn.aside, words);
    focus_fmt(words, sizeof words, focus_seconds(f));
    text_set(mn.left, words);
    controls_button_set_icon(mn.pause, paused ? ICON_RESUME : ICON_PAUSE);
}

static void refresh_tile(void)
{
    const menu_info_t *i = &mn.info;
    lv_color_t color = i->wifi_lost ? STYLE_WARNING : STYLE_TEXT;
    icon_set(mn.refresh_icon, i->wifi_lost ? ICON_WIFI : ICON_RELOAD, STYLE_ICON_36);
    icon_set_color(mn.refresh_icon, color);
    text_set(mn.refresh_title, i->wifi_lost ? "No Wi-Fi" : "Refresh");
    text_set_color(mn.refresh_title, color);
    char age[16], words[40];
    clockfmt_age(age, sizeof age, i->age_ms);
    snprintf(words, sizeof words, "Updated %s ago", age);
    text_set(mn.refresh_note, i->wifi_lost       ? "Open Wi-Fi settings"
                              : i->updating      ? "Updating"
                              : !i->have_age     ? "Nothing received yet"
                              : age[0] == '\0'   ? "Updated just now"
                                                 : words);
}

static void refresh_time(void)
{
    char words[16];
    mn.actions->clock(words, sizeof words);
    text_set(mn.time, words);
}

static void refresh_percent(void)
{
    char words[8];
    snprintf(words, sizeof words, "%d%%", (int)mn.settings->v.brightness);
    text_set(mn.percent, words);
    if (!lv_slider_is_dragged(mn.slider)) {
        controls_slider_set(mn.slider, (int)mn.settings->v.brightness);
    }
}

void menu_refresh(const menu_info_t *info)
{
    mn.info = *info;
    if (mn.open) {
        refresh_time();
        refresh_focus();
        refresh_tile();
        refresh_percent();
        lv_obj_set_hidden(mn.dot, !info->attention);
    }
}

/* ---- opening and closing ---- */

static void hide_cb(lv_timer_t *timer)
{
    if (lv_display_get_inactive_time(lv_obj_get_display(mn.panel)) < HIDE_MS) {
        lv_timer_set_period(timer, 1000);   /* touched since: look again */
        return;
    }
    menu_show(false);
}

bool menu_shown(void)
{
    return mn.open || mn.motion != AT_REST;
}

bool menu_moving(void)
{
    return mn.motion != AT_REST;
}

/* The menu's top at row `y`: one step of the motion. */
static void place(void *panel, int32_t y)
{
    if (!mn.by_pictures) {
        lv_obj_set_y(panel, y);
        return;
    }
    hal_part_t part = {.from_x = GRID_MENU.x, .from_y = GRID_MENU.y, .x = GRID_MENU.x, .w = GRID_MENU.w, .h = GRID_MENU.h};
    if (mn.open) {
        part.pixels = mn.picture->data;
        part.pixels_w = GRID_MENU.w;
        part.pixels_h = GRID_MENU.h;
        part.from_x = part.from_y = 0;
    }
    mn.slide->lay(mn.slide->ctx, mn.open ? nullptr : mn.picture->data, &part, y);
}

/* Gets the pictures ready. While it opens, the menu moves over the darkened page, drawn here; while it closes, the menu as
 * it is on screen moves over the page without it. LVGL draws nothing until finish(). */
static bool take_pictures(lv_display_t *disp)
{
    lv_obj_set_hidden(mn.panel, mn.open);
    lv_refr_now(disp);
    if (!mn.slide->begin(mn.slide->ctx)) {
        return false;
    }
    lv_display_enable_invalidation(disp, false);
    lv_obj_set_hidden(mn.panel, !mn.open);
    lv_obj_set_hidden(mn.scrim, !mn.open);
    bool ok = lv_snapshot_take_to_draw_buf(mn.open ? mn.panel : lv_screen_active(), LV_COLOR_FORMAT_RGB888, mn.picture) ==
              LV_RESULT_OK;
    lv_obj_set_hidden(mn.scrim, false);   /* no touch reaches the page before the menu has gone */
    if (!ok) {
        lv_display_enable_invalidation(disp, true);
    }
    return ok;
}

static void start(void)
{
    mn.motion = MOVING;
    refresh_time();   /* the picture that moves must not show a minute that has passed */
    mn.by_pictures = mn.slide != nullptr && take_pictures(lv_obj_get_display(mn.panel));
    lv_obj_set_hidden(mn.panel, false);
    constexpr int AWAY = -GRID_MENU.h;
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, mn.panel);
    lv_anim_set_exec_cb(&a, place);
    lv_anim_set_values(&a, mn.open ? AWAY : GRID_MENU.y, mn.open ? GRID_MENU.y : AWAY);
    lv_anim_set_duration(&a, mn.open ? OPEN_MS : CLOSE_MS);
    lv_anim_set_path_cb(&a, mn.open ? lv_anim_path_ease_out : lv_anim_path_ease_in);
    lv_anim_start(&a);
}

/* The motion is over, or cut short. */
static void finish(void)
{
    lv_anim_delete(mn.panel, place);
    bool by_pictures = mn.motion == MOVING && mn.by_pictures;
    mn.motion = AT_REST;
    if (by_pictures) {
        mn.slide->wait(mn.slide->ctx);
        lv_display_enable_invalidation(lv_obj_get_display(mn.panel), true);
    }
    lv_obj_set_y(mn.panel, GRID_MENU.y);
    lv_obj_set_hidden(mn.scrim, !mn.open);
    lv_obj_set_hidden(mn.panel, !mn.open);
    if (by_pictures) {
        lv_obj_invalidate(lv_screen_active());
        lv_obj_invalidate(lv_display_get_layer_top(lv_obj_get_display(mn.panel)));
    }
}

void menu_frame(void)
{
    if (mn.motion == ASKED) {
        start();
    } else if (mn.motion == MOVING && lv_anim_get(mn.panel, place) == nullptr) {
        bool drawn = mn.by_pictures;
        finish();
        if (drawn) {
            lv_refr_now(lv_obj_get_display(mn.panel));   /* now: a swipe that begins before it would keep the old screen */
        }
    }
}

void menu_set_slide(const hal_slide_t *slide)
{
    mn.picture = lv_draw_buf_create(LAYOUT_SCREEN_W, LAYOUT_SCREEN_H, LV_COLOR_FORMAT_RGB888, 0);
    mn.slide = mn.picture != nullptr ? slide : nullptr;
}

lv_draw_buf_t *menu_picture(void)
{
    return mn.picture;
}

void menu_close_now(void)
{
    menu_show(false);
    if (mn.motion != AT_REST) {
        finish();
    }
}

void menu_show(bool on)
{
    if (on == mn.open) {
        return;
    }
    if (mn.motion != AT_REST) {
        finish();
    }
    mn.open = on;
    mn.motion = ASKED;
    if (on) {
        lv_obj_set_hidden(mn.scrim, false);
        lv_obj_move_foreground(mn.scrim);
        lv_obj_move_foreground(mn.panel);
        menu_refresh(&mn.info);
        lv_timer_set_period(mn.hide_timer, HIDE_MS);
        lv_timer_reset(mn.hide_timer);
        lv_timer_resume(mn.hide_timer);
    } else {
        lv_timer_pause(mn.hide_timer);
    }
}

/* One handler for both directions: down on what menu_pull_from() was given, up on the menu itself. The user data is the
 * lowest place a pull may start, or -1 for the menu. */
static void drag_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    int from_y = (int)(intptr_t)lv_event_get_user_data(e);
    lv_point_t p;
    lv_indev_get_point(lv_indev_active(), &p);
    if (code == LV_EVENT_PRESSED) {
        mn.from = p;
        mn.dragging = from_y < 0 || p.y < from_y;
    } else if (mn.dragging) {
        int down = p.y - mn.from.y, aside = LV_ABS(p.x - mn.from.x);
        if (aside < PULL && (from_y < 0 ? -down : down) >= PULL) {
            mn.dragging = false;
            lv_indev_wait_release(lv_indev_active());   /* the finger is still down: no tap on what lies there now */
            menu_show(from_y >= 0);
        }
    }
}

void menu_pull_from(lv_obj_t *obj, int from_y)
{
    lv_obj_add_event_cb(obj, drag_cb, LV_EVENT_PRESSED, (void *)(intptr_t)from_y);
    lv_obj_add_event_cb(obj, drag_cb, LV_EVENT_PRESSING, (void *)(intptr_t)from_y);
}

/* ---- touches ---- */

static void outside_clicked(lv_event_t *e)
{
    (void)e;
    menu_show(false);
}

static void brightness_changed(lv_event_t *e)
{
    (void)e;
    settings_set(mn.settings, "disp.bright", controls_slider_get(mn.slider), lv_tick_get());
    refresh_percent();
}

static void minutes_clicked(lv_event_t *e)
{
    focus_set_minutes(mn.focus, (int)(intptr_t)lv_event_get_user_data(e));
    focus_toggle(mn.focus, lv_tick_get());
    refresh_focus();
}

static void pause_clicked(lv_event_t *e)
{
    (void)e;
    focus_toggle(mn.focus, lv_tick_get());
    refresh_focus();
}

static void stop_clicked(lv_event_t *e)
{
    (void)e;
    focus_stop(mn.focus);
    refresh_focus();
}

static void settings_clicked(lv_event_t *e)
{
    (void)e;
    menu_close_now();
    mn.actions->settings();
}

static void off_clicked(lv_event_t *e)
{
    (void)e;
    menu_close_now();
    mn.actions->screen_off();
}

static void refresh_clicked(lv_event_t *e)
{
    (void)e;
    if (mn.info.wifi_lost) {
        menu_close_now();
        mn.actions->wifi();
        return;
    }
    mn.actions->refresh();
    mn.info.updating = true;
    refresh_tile();
}

/* ---- building ---- */

static lv_obj_t *face(lv_obj_t *tile)
{
    lv_obj_t *obj = lv_obj_create(tile);
    lv_obj_remove_style_all(obj);
    lv_obj_set_scrollable(obj, false);
    lv_obj_set_clickable(obj, false);
    lv_obj_set_size(obj, lv_pct(100), lv_pct(100));
    return obj;
}

static lv_obj_t *words(lv_obj_t *parent, int x, int baseline, lv_text_align_t align, style_text_t style, lv_color_t color,
                       const char *text)
{
    lv_obj_t *label = text_create(parent, style, color, text);
    text_place(label, x, baseline, align);
    return label;
}

static lv_obj_t *tile_button(lv_obj_t *parent, controls_look_t look, int icon, const char *text, int x, int w, lv_event_cb_t cb,
                             int minutes)
{
    lv_obj_t *button = controls_button(parent, look, icon, text);
    lv_obj_set_width(button, w);
    lv_obj_set_pos(button, x, TILE_BUTTON_Y);
    lv_obj_add_event_cb(button, cb, LV_EVENT_CLICKED, (void *)(intptr_t)minutes);
    return button;
}

static void build_brightness(void)
{
    mn.time = words(mn.panel, 23, 86, LV_TEXT_ALIGN_LEFT, STYLE_VALUE, STYLE_TEXT, "");
    lv_obj_set_pos(icon_create(mn.panel, ICON_SUNUV, STYLE_ICON_36, STYLE_TEXT), 246, 39);
    mn.slider = controls_slider(mn.panel, 721, 56, 5, (int)mn.settings->v.brightness);
    lv_obj_set_pos(mn.slider, 300, 29);
    lv_obj_add_event_cb(mn.slider, brightness_changed, LV_EVENT_VALUE_CHANGED, nullptr);
    mn.percent = words(mn.panel, 1045, 68, LV_TEXT_ALIGN_LEFT, STYLE_TITLE, STYLE_TEXT, "");
    lv_obj_t *gear = controls_button(mn.panel, CONTROLS_ROUND, ICON_GEAR, nullptr);
    lv_obj_set_pos(gear, 1153, 19);
    lv_obj_add_event_cb(gear, settings_clicked, LV_EVENT_CLICKED, nullptr);
    mn.dot = block_create(gear, (layout_rect_t){0, 0, 12, 12}, BLOCK_MENU_TILE, 6);
    lv_obj_set_style_bg_color(mn.dot, STYLE_WARNING, 0);
    lv_obj_set_ignore_layout(mn.dot, true);
    lv_obj_align(mn.dot, LV_ALIGN_CENTER, 20, -20);
    lv_obj_set_clickable(mn.dot, false);
}

static void build_focus(void)
{
    mn.tile = block_create(mn.panel, FOCUS_AT, BLOCK_MENU_TILE, GRID_TILE_RADIUS);
    lv_obj_set_clickable(mn.tile, false);
    mn.idle = face(mn.tile);
    words(mn.idle, PAD, 42, LV_TEXT_ALIGN_LEFT, STYLE_TITLE, STYLE_TEXT, "Focus");
    words(mn.idle, FOCUS_AT.w - PAD, 39, LV_TEXT_ALIGN_RIGHT, STYLE_LABEL, STYLE_QUIET, "Tap to start, in minutes");
    constexpr int W = (FOCUS_AT.w - 2 * PAD - (FOCUS_PRESET_COUNT - 1) * GRID_TILE_GAP) / FOCUS_PRESET_COUNT;
    for (int i = 0; i < FOCUS_PRESET_COUNT; i++) {
        char minutes[8];
        snprintf(minutes, sizeof minutes, "%d", focus_preset(i));
        tile_button(mn.idle, CONTROLS_MENU, CONTROLS_NO_ICON, minutes, PAD + i * (W + GRID_TILE_GAP), W, minutes_clicked,
                    focus_preset(i));
    }
    mn.running = face(mn.tile);
    mn.title = words(mn.running, PAD, 38, LV_TEXT_ALIGN_LEFT, STYLE_BODY, STYLE_TEXT, "Focus");
    mn.aside = words(mn.running, FOCUS_AT.w - PAD, 38, LV_TEXT_ALIGN_RIGHT, STYLE_BODY, STYLE_QUIET_WEATHER, "");
    mn.left = words(mn.running, PAD, 136, LV_TEXT_ALIGN_LEFT, STYLE_VALUE, STYLE_TEXT, "");
    mn.pause = tile_button(mn.running, CONTROLS_MENU_FOCUS, ICON_PAUSE, nullptr, 354, 96, pause_clicked, 0);
    tile_button(mn.running, CONTROLS_MENU_FOCUS, ICON_STOP, nullptr, 464, 96, stop_clicked, 0);
    lv_obj_set_hidden(mn.running, true);
}

/* A tile that is one large button: an icon, a title and a line under it. */
static lv_obj_t *build_action(layout_rect_t at, icon_t icon, const char *title, const char *note, lv_event_cb_t cb)
{
    lv_obj_t *tile = block_create(mn.panel, at, BLOCK_MENU_TILE, GRID_TILE_RADIUS);
    lv_obj_set_style_bg_color(tile, STYLE_MENU_BUTTON, LV_STATE_PRESSED);
    lv_obj_add_event_cb(tile, cb, LV_EVENT_CLICKED, nullptr);
    lv_obj_set_pos(icon_create(tile, icon, STYLE_ICON_36, STYLE_TEXT), PAD, 16);
    words(tile, PAD, 113, LV_TEXT_ALIGN_LEFT, STYLE_TITLE, STYLE_TEXT, title);
    words(tile, PAD, 143, LV_TEXT_ALIGN_LEFT, STYLE_LABEL, STYLE_QUIET, note);
    return tile;
}

void menu_create(lv_obj_t *parent, settings_t *settings, focus_t *focus, const menu_actions_t *actions)
{
    mn.settings = settings;
    mn.focus = focus;
    mn.actions = actions;
    mn.scrim = lv_obj_create(parent);   /* leaves the page behind at 30% */
    lv_obj_remove_style_all(mn.scrim);
    lv_obj_set_scrollable(mn.scrim, false);
    lv_obj_set_size(mn.scrim, LAYOUT_SCREEN_W, LAYOUT_SCREEN_H);
    lv_obj_set_style_bg_color(mn.scrim, STYLE_BACKGROUND, 0);
    lv_obj_set_style_bg_opa(mn.scrim, LV_OPA_70, 0);
    lv_obj_add_event_cb(mn.scrim, outside_clicked, LV_EVENT_CLICKED, nullptr);
    mn.panel = block_create(parent, GRID_MENU, BLOCK_MENU, GRID_BLOCK_RADIUS);
    lv_obj_set_hidden(mn.scrim, true);
    lv_obj_set_hidden(mn.panel, true);
    menu_pull_from(mn.scrim, -1);
    menu_pull_from(mn.panel, -1);

    build_brightness();
    build_focus();
    build_action(OFF_AT, ICON_SCREENOFF, "Screen off", "Touch to wake", off_clicked);
    lv_obj_t *refresh = build_action(REFRESH_AT, ICON_RELOAD, "Refresh", "", refresh_clicked);
    mn.refresh_icon = lv_obj_get_child(refresh, 0);
    mn.refresh_title = lv_obj_get_child(refresh, 1);
    mn.refresh_note = lv_obj_get_child(refresh, 2);

    mn.hide_timer = lv_timer_create(hide_cb, HIDE_MS, nullptr);
    lv_timer_pause(mn.hide_timer);
}
