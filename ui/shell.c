#include "shell.h"

#include <stdio.h>
#include <string.h>

#include "all_pages.h"
#include "all_pages_screen.h"
#include "block.h"
#include "clockfmt.h"
#include "home_page.h"
#include "layout.h"
#include "menu.h"
#include "pages.h"
#include "records.h"
#include "screen_power.h"
#include "settings_page.h"
#include "slide.h"
#include "style.h"
#include "title_bar.h"
#include "top_bar.h"
#include "weather/weather.h"
#ifdef DASH_DEV_BUILD
#include "system/devstats.h"
#endif

constexpr uint32_t WIFI_GRACE_MS = 5000;       /* a connection that drops for a moment is not "lost" */
constexpr uint32_t REFRESH_WAIT_MS = 10'000;   /* "Updating" at most this long when nothing arrives */
constexpr int NIGHT_PERCENT = 78;              /* after sunset: about 20% dimmer */
/* Where a page stands without the title bar, a pull down that starts above this opens the menu, as on Home. */
constexpr int PULL_FROM = 80;
constexpr int PULL = 40;

static struct {
    settings_t    *settings;
    const store_t *store;
    const wifi_t  *wifi;
    void         (*refresh)(void *user);
    void          *refresh_user;
    lv_obj_t      *tv, *tiles[PAGE_COUNT];
    lv_obj_t      *settings_screen, *bar, *dim;
    const hal_backlight_t *light;          /* nullptr: dim with the see-through layer */
    int            page;
    time_rec_t     time;
    bool           have_time;
    /* the bar: at most one of these three has it */
    bool           in_settings;
    shell_back_fn_t sub_back;
    const char    *sub_title, *sub_note;   /* the note may be nullptr */
    const char    *screen_title, *screen_note;   /* of a smaller screen of Settings */
    shell_back_fn_t screen_back;
    lv_dir_t       swipes[PAGE_COUNT];     /* from each page; see pages_arrange() */
    struct {
        char text[40];
        bool warn;
    } note[PAGE_COUNT];                   /* shell_bar_note(): shown while its page is on screen */
    struct {
        char text[40];
        bool notice;
        void (*on_tap)(void);
    } alert[PAGE_COUNT];                  /* shell_bar_alert(): the same */
    char           name[PAGE_COUNT][48];  /* shell_bar_name(); empty: the page's own */
    top_bar_t      top[PAGE_COUNT];        /* whether a page stands under the bar */
    bool           top_forced[PAGE_COUNT];
    bool           top_changed;            /* the switch was: apply it at the next quiet tick */
    lv_indev_t    *finger;
    lv_point_t     pull_from;
    bool           may_pull;
    focus_t        focus;
    bool           all_pages_cover;        /* the all-pages screen hides everything */
    bool           wifi_lost;
    uint32_t       wifi_since;            /* when the connection was last up */
    bool           night;
    screen_power_t power;                  /* what the screen shows: the pages, the bedside clock or nothing */
    bool           blanked;                /* off and drawn black: nothing more is drawn */
    bool           waking;                 /* dark until the first picture is drawn */
    uint32_t       tick_now, tick_lv;      /* the last shell_tick()'s clock, and LVGL's at that moment */
    bool           updating;
    uint32_t       updating_since;
#ifdef DASH_DEV_BUILD
    uint16_t       dev_version;
    bool           dev_have;
#endif
} ui;

/* ---- the bar ---- */

static void refresh_pages(uint32_t now_ms);

static void update_bar(void)
{
    bool busy = ui.in_settings || ui.sub_back != nullptr;
    title_bar_show(busy || shell_bar_on(ui.page));
    const char *name = ui.name[ui.page][0] != '\0' ? ui.name[ui.page] : page_name((page_id_t)ui.page);
    const char *screen = ui.screen_back != nullptr ? ui.screen_title : "Settings";
    title_bar_set_name(ui.in_settings ? screen : ui.sub_back != nullptr ? ui.sub_title : name);
    if (busy) {
        const char *note = ui.in_settings ? ui.screen_note : ui.sub_back != nullptr ? ui.sub_note : nullptr;
        title_bar_set_note(note != nullptr ? note : "", false);
    } else {
        title_bar_set_note(ui.note[ui.page].text, ui.note[ui.page].warn);
    }
    title_bar_set_alert(busy ? "" : ui.alert[ui.page].text, ui.alert[ui.page].notice, ui.alert[ui.page].on_tap);
    lv_obj_set_scrollable(ui.tv, !busy);
}

bool shell_bar_on(int page)
{
    return page > PAGE_HOME && page < PAGE_COUNT && ui.top[page].shown;
}

void shell_bar_force(int page, bool on)
{
    if (page >= 0 && page < PAGE_COUNT) {
        ui.top_forced[page] = on;
    }
}

static bool has_warning(int page)
{
    return (ui.note[page].warn && ui.note[page].text[0] != '\0') || ui.alert[page].text[0] != '\0';
}

static bool finger_down(void)
{
    return ui.finger != nullptr && lv_indev_get_state(ui.finger) == LV_INDEV_STATE_PRESSED;
}

static void forget_pictures(void)
{
    slide_drop();
    all_pages_screen_forget();
}

/* Brings the bar of every page up to date and lays out again the pages where it came or went. Not in the middle of a
 * touch; the tick leaves it out while something slides. */
static void step_bars(uint32_t now_ms)
{
    if (finger_down()) {
        return;
    }
    bool always = ui.settings->v.top_bar != 0;
    bool seen = !ui.in_settings && ui.sub_back == nullptr && cover_shown() == COVER_NONE && !all_pages_screen_shown();
    bool changed = false;
    for (int i = PAGE_HOME + 1; i < PAGE_COUNT; i++) {
        top_bar_in_t in = {.always = always, .forced = ui.top_forced[i], .warning = has_warning(i),
                           .on_screen = seen && i == ui.page};
        bool moved;
        if (ui.top_changed) {
            bool shown = always || in.forced || in.warning;
            moved = shown != ui.top[i].shown;
            top_bar_reset(&ui.top[i], shown, now_ms);
        } else {
            moved = top_bar_step(&ui.top[i], &in, now_ms);
        }
        if (moved) {
            page_refresh((page_id_t)i, ui.store, now_ms);
            changed = true;
        }
    }
    ui.top_changed = false;
    if (changed) {
        update_bar();
        forget_pictures();
    }
}

/* The menu is pulled down from the title bar, and Home sees to its own. A page without the bar needs this. */
static void finger_pressed(lv_event_t *e)
{
    (void)e;
    lv_indev_get_point(ui.finger, &ui.pull_from);
    ui.may_pull = ui.pull_from.y < PULL_FROM && ui.page != PAGE_HOME && !shell_bar_on(ui.page) && !ui.in_settings &&
                  ui.sub_back == nullptr && cover_shown() == COVER_NONE && !menu_shown() && !all_pages_screen_shown();
}

static void finger_pull(void)
{
    if (!ui.may_pull || !finger_down()) {
        return;
    }
    lv_point_t p;
    lv_indev_get_point(ui.finger, &p);
    int down = p.y - ui.pull_from.y, aside = LV_ABS(p.x - ui.pull_from.x);
    if (aside >= PULL) {
        ui.may_pull = false;   /* it changes the page */
    } else if (down >= PULL && !slide_active()) {
        ui.may_pull = false;
        lv_indev_wait_release(ui.finger);   /* the finger is still down: no tap on what lies there now */
        menu_show(true);
    }
}

static void watch_finger(void)
{
    for (lv_indev_t *i = lv_indev_get_next(nullptr); i != nullptr; i = lv_indev_get_next(i)) {
        if (lv_indev_get_type(i) == LV_INDEV_TYPE_POINTER) {
            ui.finger = i;
            lv_indev_add_event_cb(i, finger_pressed, LV_EVENT_PRESSED, nullptr);
            return;
        }
    }
}

/* The slider, the night and Screen off all come through here. With a backlight it is set, else a see-through black layer
 * stands in for it: 100 percent = no layer, and the lowest setting (5 percent) still stays readable. The bedside clock is
 * dark enough by itself. */
static void refresh_dim(void)
{
    int percent = (int)ui.settings->v.brightness * (ui.night && cover_shown() != COVER_BEDSIDE ? NIGHT_PERCENT : 100) / 100;
    if (ui.light != nullptr) {
        ui.light->set(ui.light->ctx, cover_shown() == COVER_OFF || ui.waking ? 0 : percent);
        return;
    }
    lv_obj_set_style_bg_opa(ui.dim, (lv_opa_t)((100 - percent) * 255 * 9 / 1000), 0);
}

void shell_set_backlight(const hal_backlight_t *light)
{
    ui.light = light;
    lv_obj_set_hidden(ui.dim, light != nullptr);
    refresh_dim();
}

void shell_set_slide(const hal_slide_t *slide, const store_t *store)
{
    slide_init(slide, ui.tv, ui.tiles, store);
    menu_set_slide(slide);
    all_pages_screen_set_slide(slide);
}

void shell_frame(void)
{
    lv_display_t *disp = lv_obj_get_display(ui.tv);
    if (cover_shown() == COVER_OFF && !ui.blanked && !slide_active()) {
        lv_refr_now(disp);   /* black, and then nothing is drawn until the screen comes on */
        lv_display_enable_invalidation(disp, false);
        ui.blanked = true;
    }
    if (ui.waking) {
        lv_refr_now(disp);
        ui.waking = false;
        refresh_dim();   /* the light comes on over a finished picture */
    }
    all_pages_screen_finger();
    finger_pull();
    if (!slide_active()) {
        menu_frame();
        all_pages_screen_frame();
    }
    slide_frame(ui.page, !ui.in_settings && cover_shown() == COVER_NONE && !menu_shown() && !all_pages_screen_shown());
}

/* Nothing on a page moves while something covers it. */
static void update_hidden(void)
{
    refresh_dim();
    bool covered = cover_shown() != COVER_NONE;
    lv_obj_set_hidden(ui.tv, ui.in_settings || covered || ui.all_pages_cover);
    lv_obj_set_hidden(ui.settings_screen, !ui.in_settings || covered || ui.all_pages_cover);
}

void shell_bar_note(int page, const char *text, bool warn)
{
    if (page < 0 || page >= PAGE_COUNT || (warn == ui.note[page].warn && strcmp(text, ui.note[page].text) == 0)) {
        return;
    }
    ui.note[page].warn = warn;
    snprintf(ui.note[page].text, sizeof ui.note[page].text, "%s", text);
    update_bar();
}

void shell_bar_alert(int page, const char *text, bool notice, void (*on_tap)(void))
{
    if (page < 0 || page >= PAGE_COUNT) {
        return;
    }
    ui.alert[page].on_tap = on_tap;
    if (notice == ui.alert[page].notice && strcmp(text, ui.alert[page].text) == 0) {
        return;
    }
    ui.alert[page].notice = notice;
    snprintf(ui.alert[page].text, sizeof ui.alert[page].text, "%s", text);
    update_bar();
}

void shell_bar_name(int page, const char *name)
{
    if (page < 0 || page >= PAGE_COUNT || strncmp(name, ui.name[page], sizeof ui.name[page] - 1) == 0) {
        return;
    }
    snprintf(ui.name[page], sizeof ui.name[page], "%s", name);
    update_bar();
}

void shell_bar_subpage(const char *title, shell_back_fn_t back)
{
    ui.sub_title = title;
    ui.sub_back = back;
    ui.sub_note = nullptr;
    update_bar();
}

void shell_bar_subpage_note(const char *text)
{
    ui.sub_note = text;
    update_bar();
}

void shell_bar_settings(const char *title, const char *note, shell_back_fn_t back_cb)
{
    ui.screen_title = title;
    ui.screen_note = note;
    ui.screen_back = back_cb;
    update_bar();
}

/* ---- pages, Settings and the menu ---- */

static void go_to_page(int index)
{
    lv_obj_update_layout(ui.tv);
    lv_tileview_set_tile(ui.tv, ui.tiles[index], LV_ANIM_OFF);
    lv_obj_set_scroll_dir(ui.tv, ui.swipes[index]);
    ui.page = index;
}

/* The tile view keeps the swipes a tile was made with, so set them again after it has. */
static void swipe_ended(lv_event_t *e)
{
    (void)e;
    lv_obj_set_scroll_dir(ui.tv, ui.swipes[ui.page]);
}

/* LVGL drops a finger's movement towards a direction the tile view may not scroll, so on the first or last page a page
 * pulled part of the way would not follow the finger back. While the pages move, the directions are those of where they
 * are. */
static void swiping(lv_event_t *e)
{
    (void)e;
    if (ui.swipes[ui.page] == LV_DIR_NONE) {
        return;
    }
    int32_t x = lv_obj_get_scroll_x(ui.tv), last = 0;
    for (int i = 0; i < PAGE_COUNT; i++) {
        if (ui.swipes[i] != LV_DIR_NONE) {
            last = LV_MAX(last, lv_obj_get_x(ui.tiles[i]));
        }
    }
    lv_obj_set_scroll_dir(ui.tv, (lv_dir_t)((x > 0 ? LV_DIR_LEFT : 0) | (x < last ? LV_DIR_RIGHT : 0)));
}

static void tile_changed(lv_event_t *e)
{
    (void)e;
    lv_obj_t *active = lv_tileview_get_tile_active(ui.tv);
    for (int i = 0; i < PAGE_COUNT; i++) {
        if (ui.tiles[i] == active) {
            ui.page = i;
        }
    }
    update_bar();
}

int shell_page(void)
{
    return ui.page;
}

void shell_show_page(int index)
{
    if (index < 0 || index >= PAGE_COUNT) {
        return;
    }
    all_pages_screen_close_now();
    ui.in_settings = false;
    settings_page_close();
    update_hidden();
    go_to_page(index);
    update_bar();
}

void shell_show_settings(bool on)
{
    all_pages_screen_close_now();
    if (on) {
        settings_page_open();
    } else {
        settings_page_close();
    }
    ui.in_settings = on;
    update_hidden();
    update_bar();
}

static void back(void)
{
    if (ui.in_settings && ui.screen_back != nullptr) {
        ui.screen_back();
    } else if (!ui.in_settings && ui.sub_back != nullptr) {
        ui.sub_back();
    } else {
        shell_show_page(PAGE_HOME);
    }
}

void shell_show_menu(bool on)
{
    if (on) {
        all_pages_screen_close_now();
    }
    menu_show(on);
}

static void open_settings(void)
{
    shell_show_settings(true);   /* it opens on Wi-Fi, so the "No Wi-Fi" tile uses it too */
}

static void screen_off(void)
{
    shell_show_cover(COVER_OFF);
}

static void ask_refresh(void)
{
    if (ui.refresh != nullptr) {
        ui.refresh(ui.refresh_user);
    }
    ui.updating = true;
    ui.updating_since = lv_tick_get();
}

static uint32_t now_ms_at_touch(void);

/* The time as it is this moment, for the menu: its picture must not show the minute of the last tick. */
static void clock_text(char *buf, size_t n)
{
    time_rec_t time;
    bool have = store_read(ui.store, STORE_TIME, &time, sizeof time, now_ms_at_touch(), nullptr) && time.hour >= 0;
    clockfmt_time(buf, n, nullptr, 0, have ? time.hour : -1, have ? time.minute : 0, ui.settings->v.time_fmt != TIME_FMT_12H);
}

static const menu_actions_t ACTIONS = {.settings = open_settings, .wifi = open_settings, .screen_off = screen_off,
                                       .refresh = ask_refresh, .clock = clock_text};

/* ---- the all-pages screen ---- */

/* Which tiles carry an amber dot. */
static all_pages_dots_t all_pages_dots(uint32_t now_ms)
{
    static printer_rec_t printer;   /* 2 KB and more: keep it off the UI task's stack */
    static usage_rec_t   usage;
    store_info_t         info = {};
    all_pages_dots_t     dots = {};
    if (store_read(ui.store, STORE_PRINTER, &printer, sizeof printer, now_ms, &info) && info.src != SRC_NONE) {
        dots.printer = all_pages_printer_dot(&printer, info.freshness, home_page_memory());
    }
    if (store_read(ui.store, STORE_USAGE, &usage, sizeof usage, now_ms, &info) && info.src != SRC_NONE) {
        dots.usage = all_pages_usage_dot(&usage, info.age_ms);
    }
    return dots;
}

/* The clock of shell_tick(), also between two ticks. */
static uint32_t now_ms_at_touch(void)
{
    return ui.tick_now + lv_tick_elaps(ui.tick_lv);
}

/* Not over Settings, a sub-page (its keyboard reaches the bottom edge), the menu or a cover. */
static bool all_pages_allowed(void)
{
    return !ui.in_settings && ui.sub_back == nullptr && !menu_shown() && cover_shown() == COVER_NONE;
}

void shell_show_all_pages(bool on)
{
    if (on && !all_pages_allowed()) {
        return;
    }
    int page = on ? slide_end_now() : -1;   /* a swipe that is still settling */
    if (page >= 0) {
        go_to_page(page);
        update_bar();
    }
    all_pages_screen_show(on, (page_id_t)ui.page, all_pages_dots(now_ms_at_touch()));
}

static void all_pages_open(void)
{
    shell_show_all_pages(true);
}

/* A tile of a page: as shell_show_page(), but the all-pages screen stays, to slide away over the page. */
static void all_pages_page(page_id_t id)
{
    ui.in_settings = false;
    settings_page_close();
    go_to_page(id);
    update_bar();
    page_refresh(id, ui.store, now_ms_at_touch());
}

static void all_pages_covering(bool on)
{
    ui.all_pages_cover = on;
    update_hidden();
}

static void all_pages_aim(page_id_t id)
{
    (void)block_page_ready(id < PAGE_COUNT ? ui.tiles[id] : ui.settings_screen);
}

static const all_pages_actions_t ALL_PAGES_ACTIONS = {
    .allowed = all_pages_allowed, .open = all_pages_open, .page = all_pages_page, .settings = open_settings,
    .covering = all_pages_covering, .aim = all_pages_aim};

static void refresh_menu(uint32_t now_ms)
{
    store_info_t info = {};
    bool have = store_info(ui.store, page_record((page_id_t)ui.page), now_ms, &info) && info.src != SRC_NONE;
    if (ui.updating) {
        uint32_t waited = lv_tick_elaps(ui.updating_since);
        ui.updating = waited < REFRESH_WAIT_MS && (!have || info.age_ms > waited);
    }
    menu_refresh(&(menu_info_t){.wifi_lost = ui.wifi_lost, .attention = pages_attention(now_ms), .updating = ui.updating,
                                .have_age = have, .age_ms = info.age_ms});
}

/* ---- the covers ---- */

/* Puts the cover of `kind` up or takes it away. A screen that was off is brought up to date before it is lit. */
static void apply_cover(cover_kind_t kind)
{
    cover_kind_t was = cover_shown();
    if (kind != COVER_NONE) {
        menu_close_now();
        all_pages_screen_close_now();
    }
    bool wake = was == COVER_OFF && kind != COVER_OFF;
    if (wake) {
        ui.waking = true;
        if (ui.blanked) {
            lv_display_t *disp = lv_obj_get_display(ui.tv);
            ui.blanked = false;
            lv_display_enable_invalidation(disp, true);
            lv_obj_invalidate(lv_screen_active());
            lv_obj_invalidate(lv_display_get_layer_top(disp));
        }
    }
    cover_show(kind);
    update_hidden();
    if (wake) {
        slide_forget();   /* the pictures of the neighbours are from before */
        refresh_pages(now_ms_at_touch());
    }
}

static void uncovered(cover_kind_t was)
{
    screen_power_touch(&ui.power, now_ms_at_touch());
    cover_show(was);   /* cover.c has taken it away already; apply_cover() wants to see what it was */
    apply_cover(COVER_NONE);
    if (was == COVER_BEDSIDE) {
        shell_show_page(PAGE_HOME);
    }
}

void shell_show_cover(cover_kind_t kind)
{
    static const screen_show_t SHOWS[] = {[COVER_NONE] = SCREEN_PAGES, [COVER_OFF] = SCREEN_OFF, [COVER_BEDSIDE] = SCREEN_CLOCK};
    screen_power_set(&ui.power, SHOWS[kind], now_ms_at_touch());
    apply_cover(kind);
}

/* "Screen off", sleep, the night and the bedside clock: core/screen_power.c decides. */
static void refresh_cover(uint32_t now_ms)
{
    const settings_values_t *v = &ui.settings->v;
    screen_power_in_t in = {
        .idle_ms = lv_display_get_inactive_time(lv_obj_get_display(ui.tv)),
        .minute = ui.have_time ? time_rec_minute(&ui.time) : -1,
        .sleep_s = v->sleep_s,
        .night_on = v->auto_off != 0, .night_from = (int)v->off_from, .night_to = (int)v->off_to,
        .clock_on = v->bed_on != 0, .clock_from = (int)v->bed_from, .clock_to = (int)v->bed_to,
        .focus = ui.focus.state != FOCUS_IDLE || ui.focus.done,
        .code = settings_page_code_shown(),
        .busy = ui.in_settings || ui.sub_back != nullptr,
    };
    static const cover_kind_t COVERS[] = {[SCREEN_PAGES] = COVER_NONE, [SCREEN_CLOCK] = COVER_BEDSIDE, [SCREEN_OFF] = COVER_OFF};
    cover_kind_t want = COVERS[screen_power_run(&ui.power, &in, now_ms)];
    if (want != cover_shown()) {
        apply_cover(want);
    }
}

/* ---- time, brightness, Wi-Fi ---- */

static void refresh_clock(void)
{
    char time[16], half[4], text[24], date[40] = "";
    int hour = ui.have_time ? ui.time.hour : -1;
    clockfmt_time(time, sizeof time, half, sizeof half, hour, ui.time.minute, ui.settings->v.time_fmt != TIME_FMT_12H);
    snprintf(text, sizeof text, "%s%s%s", time, half[0] != '\0' ? " " : "", half);
    title_bar_set_clock(text);
    if (ui.have_time) {
        snprintf(date, sizeof date, "%s %d %s", clockfmt_weekday(ui.time.weekday), ui.time.day, clockfmt_month(ui.time.month));
    }
    cover_set_time(time, date);
}

static void refresh_night(uint32_t now_ms)
{
    static weather_rec_t weather;   /* 2.6 KB: keep it off the UI task's stack */
    static uint16_t version;
    static int8_t minute_seen = -1;
    store_info_t info;
    if (!store_info(ui.store, STORE_WEATHER, now_ms, &info) || (info.version == version && ui.time.minute == minute_seen)) {
        return;
    }
    version = info.version;
    minute_seen = ui.time.minute;
    opt_i16_t minute = {.valid = ui.have_time, .v = (int16_t)(ui.time.hour * 60 + ui.time.minute)};
    bool night = store_read(ui.store, STORE_WEATHER, &weather, sizeof weather, now_ms, nullptr) &&
                 weather_is_dark(&weather, minute);
    if (night != ui.night) {
        ui.night = night;
        refresh_dim();
    }
}

static void refresh_wifi(void)
{
    if (ui.wifi == nullptr || ui.wifi->st.state == HAL_WIFI_CONNECTED) {
        ui.wifi_since = lv_tick_get();
    }
    ui.wifi_lost = lv_tick_elaps(ui.wifi_since) >= WIFI_GRACE_MS;
}

static void on_setting(const char *key, void *user)
{
    (void)user;
    slide_forget();   /* a setting can change any page */
    if (strcmp(key, "disp.bright") == 0) {
        refresh_dim();
    } else if (strcmp(key, "time.fmt") == 0) {
        refresh_clock();
    } else if (strcmp(key, "pg.bar") == 0) {
        ui.top_changed = true;   /* shell_tick() lays the pages out again, once no finger is down */
    } else if (strcmp(key, "pg.order") == 0 || strcmp(key, "pg.hide") == 0) {
        pages_arrange(ui.tiles, ui.swipes);
        go_to_page(ui.page);
        all_pages_screen_rebuild();
    }
}

focus_t *shell_focus(void)
{
    return &ui.focus;
}

bool shell_wifi_lost(void)
{
    return ui.wifi_lost;
}

void shell_set_wifi(const wifi_t *wifi)
{
    ui.wifi = wifi;
}

void shell_on_refresh(void (*refresh)(void *user), void *user)
{
    ui.refresh = refresh;
    ui.refresh_user = user;
}

/* ---- build ---- */

static void build_pages(lv_obj_t *parent)
{
    ui.tv = lv_tileview_create(parent);
    lv_obj_set_size(ui.tv, LAYOUT_SCREEN_W, LAYOUT_SCREEN_H);   /* behind the title bar, so a page background runs up to the top */
    lv_obj_set_style_bg_opa(ui.tv, LV_OPA_TRANSP, 0);
    lv_obj_set_scrollbar_mode(ui.tv, LV_SCROLLBAR_MODE_OFF);
    for (int i = 0; i < PAGE_COUNT; i++) {
        ui.tiles[i] = lv_tileview_add_tile(ui.tv, (uint8_t)i, 0, LV_DIR_HOR);
        page_build((page_id_t)i, ui.tiles[i]);
    }
    pages_arrange(ui.tiles, ui.swipes);
    lv_obj_set_scroll_dir(ui.tv, ui.swipes[PAGE_HOME]);
    lv_obj_add_event_cb(ui.tv, swiping, LV_EVENT_SCROLL, nullptr);
    lv_obj_add_event_cb(ui.tv, swipe_ended, LV_EVENT_SCROLL_END, nullptr);
    lv_obj_add_event_cb(ui.tv, tile_changed, LV_EVENT_VALUE_CHANGED, nullptr);
}

void shell_init(lv_obj_t *parent, settings_t *settings, const store_t *store)
{
    ui.settings = settings;
    ui.store = store;
    ui.wifi_since = lv_tick_get();
    ui.time.hour = -1;
    screen_power_init(&ui.power, 0);
    focus_init(&ui.focus, (int)settings->v.focus_mins);
    pages_init(settings);
    for (int i = 0; i < PAGE_COUNT; i++) {
        top_bar_reset(&ui.top[i], settings->v.top_bar != 0, 0);
    }
    watch_finger();
    lv_obj_set_style_bg_color(parent, STYLE_BACKGROUND, 0);
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, 0);
    lv_obj_set_scrollable(parent, false);

    build_pages(parent);
    ui.settings_screen = settings_page_build(parent, settings);
    lv_obj_set_hidden(ui.settings_screen, true);
    ui.bar = title_bar_create(parent, back);
    menu_create(parent, settings, &ui.focus, &ACTIONS);
    menu_pull_from(ui.bar, LAYOUT_SCREEN_H);
    all_pages_screen_create(parent, settings, &ALL_PAGES_ACTIONS);
    cover_create(parent, uncovered);

    ui.dim = lv_obj_create(lv_layer_top());   /* over everything; touches pass through */
    lv_obj_remove_style_all(ui.dim);
    lv_obj_set_size(ui.dim, LAYOUT_SCREEN_W, LAYOUT_SCREEN_H);
    lv_obj_set_style_bg_color(ui.dim, lv_color_black(), 0);
    lv_obj_set_clickable(ui.dim, false);

    settings_subscribe(settings, on_setting, nullptr);
    refresh_dim();
    refresh_clock();
    update_bar();
}

/* ---- the tick ---- */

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
    title_bar_set_dev(s);
}
#endif

/* Everything that was left alone while the screen was off. */
static void refresh_pages(uint32_t now_ms)
{
    refresh_clock();
    refresh_night(now_ms);
    for (int i = 0; i < PAGE_COUNT; i++) {
        page_refresh((page_id_t)i, ui.store, now_ms);
    }
}

void shell_tick(uint32_t now_ms)
{
    ui.tick_now = now_ms;
    ui.tick_lv = lv_tick_get();
    if (slide_active() || menu_moving() || all_pages_screen_moving()) {
        return;   /* refreshing the pages takes longer than a step of the motion: they are brought up to date after it */
    }
    /* The time record is the only source of the clock. Without one it keeps "--:--". */
    time_rec_t t;
    if (store_read(ui.store, STORE_TIME, &t, sizeof t, now_ms, nullptr) &&
        memcmp(&t, &ui.time, sizeof t) != 0) {
        ui.time = t;
        ui.have_time = t.hour >= 0;
        refresh_clock();
    }
    (void)focus_tick(&ui.focus, lv_tick_get());   /* the same clock as the touches in menu.c */
    focus_track_end(&ui.focus, ui.have_time ? time_rec_minute(&ui.time) : -1);
    refresh_wifi();
    refresh_cover(now_ms);
    if (cover_shown() == COVER_OFF) {
        return;   /* nothing is drawn; the data keeps arriving in the store */
    }
    refresh_night(now_ms);
    for (int i = 0; i < PAGE_COUNT; i++) {
        page_refresh((page_id_t)i, ui.store, now_ms);
    }
    step_bars(now_ms);
    refresh_menu(now_ms);
    if (all_pages_screen_shown()) {
        all_pages_screen_set_dots(all_pages_dots(now_ms));
    }
#ifdef DASH_DEV_BUILD
    refresh_dev(now_ms);
#endif
}
