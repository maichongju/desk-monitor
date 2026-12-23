#include "shell.h"

#include <stdio.h>
#include <string.h>

#include "bedside.h"
#include "clockfmt.h"
#include "layout.h"
#include "menu.h"
#include "pages.h"
#include "records.h"
#include "settings_page.h"
#include "slide.h"
#include "style.h"
#include "title_bar.h"
#include "weather/weather.h"
#ifdef DASH_DEV_BUILD
#include "system/devstats.h"
#endif

constexpr uint32_t WIFI_GRACE_MS = 5000;       /* a connection that drops for a moment is not "lost" */
constexpr uint32_t REFRESH_WAIT_MS = 10'000;   /* "Updating" at most this long when nothing arrives */
constexpr int NIGHT_PERCENT = 78;              /* after sunset: about 20% dimmer */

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
    focus_t        focus;
    bool           wifi_lost;
    uint32_t       wifi_since;            /* when the connection was last up */
    bool           night;
    bool           updating;
    uint32_t       updating_since;
#ifdef DASH_DEV_BUILD
    uint16_t       dev_version;
    bool           dev_have;
#endif
} ui;

/* ---- the bar ---- */

static void update_bar(void)
{
    bool busy = ui.in_settings || ui.sub_back != nullptr;
    title_bar_show(busy || ui.page != PAGE_HOME);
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

/* The slider, the night and Screen off all come through here. With a backlight it is set, else a see-through black layer
 * stands in for it: 100 percent = no layer, and the lowest setting (5 percent) still stays readable. The bedside clock is
 * dark enough by itself. */
static void refresh_dim(void)
{
    int percent = (int)ui.settings->v.brightness * (ui.night && cover_shown() != COVER_BEDSIDE ? NIGHT_PERCENT : 100) / 100;
    if (ui.light != nullptr) {
        ui.light->set(ui.light->ctx, cover_shown() == COVER_OFF ? 0 : percent);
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
}

void shell_frame(void)
{
    slide_frame(ui.page, !ui.in_settings && cover_shown() == COVER_NONE && !menu_shown());
}

/* Nothing on a page moves while something covers it. */
static void update_hidden(void)
{
    refresh_dim();
    bool covered = cover_shown() != COVER_NONE;
    lv_obj_set_hidden(ui.tv, ui.in_settings || covered);
    lv_obj_set_hidden(ui.settings_screen, !ui.in_settings || covered);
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
    ui.in_settings = false;
    settings_page_close();
    update_hidden();
    go_to_page(index);
    update_bar();
}

void shell_show_settings(bool on)
{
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

static const menu_actions_t ACTIONS = {
    .settings = open_settings, .wifi = open_settings, .screen_off = screen_off, .refresh = ask_refresh};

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

static void uncovered(cover_kind_t was)
{
    update_hidden();
    if (was == COVER_BEDSIDE) {
        shell_show_page(PAGE_HOME);
    }
}

void shell_show_cover(cover_kind_t kind)
{
    menu_show(false);
    cover_show(kind);
    update_hidden();
}

static void refresh_bedside(void)
{
    const settings_values_t *v = &ui.settings->v;
    int minute = ui.have_time ? ui.time.hour * 60 + ui.time.minute : -1;
    if (cover_shown() == COVER_BEDSIDE) {
        if (v->bed_on != 0 && minute >= 0 && !bedside_hours((int)v->bed_from, (int)v->bed_to, minute)) {
            shell_show_cover(COVER_NONE);   /* the hours are over */
        }
        return;
    }
    /* Not over something the owner is in the middle of, nor over a timer. */
    bool busy = cover_shown() != COVER_NONE || ui.in_settings || ui.sub_back != nullptr || menu_shown() ||
                ui.focus.state != FOCUS_IDLE || ui.focus.done;
    uint32_t idle = lv_display_get_inactive_time(lv_obj_get_display(ui.tv));
    if (!busy && bedside_due(v->bed_on != 0, (int)v->bed_from, (int)v->bed_to, minute, idle)) {
        shell_show_cover(COVER_BEDSIDE);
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
    } else if (strcmp(key, "pg.order") == 0 || strcmp(key, "pg.hide") == 0) {
        pages_arrange(ui.tiles, ui.swipes);
        go_to_page(ui.page);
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
    lv_obj_add_event_cb(ui.tv, swipe_ended, LV_EVENT_SCROLL_END, nullptr);
    lv_obj_add_event_cb(ui.tv, tile_changed, LV_EVENT_VALUE_CHANGED, nullptr);
}

void shell_init(lv_obj_t *parent, settings_t *settings, const store_t *store)
{
    ui.settings = settings;
    ui.store = store;
    ui.wifi_since = lv_tick_get();
    focus_init(&ui.focus, (int)settings->v.focus_mins);
    pages_init(settings);
    lv_obj_set_style_bg_color(parent, STYLE_BACKGROUND, 0);
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, 0);
    lv_obj_set_scrollable(parent, false);

    build_pages(parent);
    ui.settings_screen = settings_page_build(parent, settings);
    lv_obj_set_hidden(ui.settings_screen, true);
    ui.bar = title_bar_create(parent, back);
    menu_create(parent, settings, &ui.focus, &ACTIONS);
    menu_pull_from(ui.bar, LAYOUT_SCREEN_H);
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

void shell_tick(uint32_t now_ms)
{
    if (slide_active()) {
        return;   /* refreshing the pages takes longer than a step of the slide: they are brought up to date after it */
    }
    /* The time record is the only source of the clock. Without one it keeps "--:--". */
    time_rec_t t;
    if (store_read(ui.store, STORE_TIME, &t, sizeof t, now_ms, nullptr) &&
        (!ui.have_time || memcmp(&t, &ui.time, sizeof t) != 0)) {
        ui.time = t;
        ui.have_time = true;
        refresh_clock();
    }
    (void)focus_tick(&ui.focus, lv_tick_get());   /* the same clock as the touches in menu.c */
    focus_track_end(&ui.focus, ui.have_time ? ui.time.hour * 60 + ui.time.minute : -1);
    refresh_wifi();
    refresh_night(now_ms);
    refresh_bedside();
    for (int i = 0; i < PAGE_COUNT; i++) {
        page_refresh((page_id_t)i, ui.store, now_ms);
    }
    refresh_menu(now_ms);
#ifdef DASH_DEV_BUILD
    refresh_dev(now_ms);
#endif
}
