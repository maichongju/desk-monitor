/* The Printer page: which of its screens shows, what stands on it, and the touches. The pieces are in the files of
 * printer_blocks.h; what they say comes from core/printer/printer_view.h. */
#include "printer_page.h"

#include <string.h>

#include "home_text.h"
#include "layout.h"
#include "pages.h"
#include "printer_blocks.h"
#include "records.h"
#include "shell.h"
#include "weather/weather.h"

constexpr uint32_t PICKED_MS = 15'000;   /* a unit the owner tapped to; then the one in use comes back */
constexpr int ALERTS_MAX = PRINTER_HMS_MAX + 1;

typedef enum : uint8_t { SHOW_PAGE, SHOW_LIST, SHOW_WARNING, SHOW_WARNING_OF_LIST, SHOW_SETUP } show_t;

/* A layout is built once and stays until one of these changes. */
typedef struct {
    printer_view_state_t state;
    printer_look_t       look;
    bool                 ring, chamber, header;
    bool                 bar;                        /* the title bar stands over the page */
    uint8_t              slots;                      /* of the unit shown; 0 without any */
    uint8_t              tiles;                      /* all units at once, */
    uint8_t              tile_slots[PRINTER_TILES_MAX];
    uint16_t             link_version;               /* the printers to choose from */
} layout_key_t;

/* What is worked out of the record on every refresh. */
typedef struct {
    printer_progress_t progress;
    printer_unit_t     units[PRINTER_UNIT_LIST_MAX];
    printer_tile_t     tiles[PRINTER_TILES_MAX];
    int                unit_count, tile_count, shown;
} content_t;

static struct {
    settings_t        *settings;
    printer_canvas_t   c;
    show_t             show;
    layout_key_t       key;
    bool               built;
    bool               waits;
    uint32_t           since;               /* it can have a report since then */
    printer_rec_t      rec;                 /* these are too large for the ui task's stack */
    printer_link_rec_t link;
    printer_alert_t    alerts[ALERTS_MAX];
    printer_alert_t    opened;              /* the warning on screen */
    content_t          now;
    int                alert_count;
    uint16_t           version, link_version;
    bool               have, have_link;
    int                last_unit;           /* shown before, */
    int                picked;              /* tapped to, or -1 */
    uint32_t           picked_ms, now_ms;
    bool               saved;               /* a sign-in was saved here a moment ago */
    uint32_t           saved_ms;
    bool               attention;
} pp;

/* ---- the screens over the page ---- */

static void show_the_page(void)
{
    pp.show = SHOW_PAGE;
    pp.built = false;   /* the next refresh builds it */
    shell_bar_subpage(nullptr, nullptr);
}

static void open_warning(int i, bool of_list);
static void open_list(void);

static void leave_screen(void)
{
    if (pp.show == SHOW_WARNING_OF_LIST && pp.alert_count > 0) {
        open_list();
        return;
    }
    if (pp.show == SHOW_SETUP) {
        printer_setup_screen_close();
    }
    show_the_page();
}

static void row_chosen(int row)
{
    if (row < pp.alert_count) {
        open_warning(row, true);
    }
}

static void name_list(void)
{
    shell_bar_subpage(printer_warning_count(&pp.rec) > 0 ? "Warnings" : "Notices", leave_screen);
}

static void open_list(void)
{
    pp.show = SHOW_LIST;
    pp.c.bar = true;
    name_list();
    printer_warnings_build(&pp.c, pp.alerts, pp.alert_count, row_chosen);
}

static void open_warning(int i, bool of_list)
{
    pp.show = of_list ? SHOW_WARNING_OF_LIST : SHOW_WARNING;
    pp.opened = pp.alerts[i];
    pp.c.bar = true;
    shell_bar_subpage(pp.opened.sev == HMS_COMMON ? "Notice" : "Warning", leave_screen);
    printer_warning_build(&pp.c, &pp.opened);
}

static void alert_tapped(void)
{
    if (pp.alert_count == 1) {
        open_warning(0, false);
    } else if (pp.alert_count > 1) {
        open_list();
    }
}

static void setup_done(bool saved)
{
    if (saved) {
        pp.saved = true;
        pp.saved_ms = pp.now_ms;
        pp.have_link = false;   /* until the link says what it does with it */
    }
    show_the_page();
}

static void setup_clicked(lv_event_t *e)
{
    (void)e;
    pp.show = SHOW_SETUP;
    pp.c.bar = true;
    shell_bar_subpage("Set up printer", leave_screen);
    printer_setup_screen_open(&pp.c, setup_done);
}

static void retry_clicked(lv_event_t *e)
{
    (void)e;
    printer_try_again();
}

/* Brings the open screen up to date, or closes it when there is nothing left to show. */
static void refresh_screen(bool report)
{
    if (pp.show == SHOW_SETUP) {
        printer_setup_screen_refresh();
    } else if (!report || (pp.show == SHOW_LIST && pp.alert_count == 0)) {
        show_the_page();
    } else if (pp.show == SHOW_LIST) {
        name_list();   /* the last warning may be gone and a notice left */
        printer_warnings_refresh(pp.alerts, pp.alert_count);
    } else {
        printer_warning_refresh(printer_alert_find(pp.alerts, (size_t)pp.alert_count, &pp.opened) >= 0);
    }
}

/* ---- the page ---- */

static void build_message(void)
{
    printer_message_t message;
    if (!printer_view_message(pp.key.state, &message)) {
        return;
    }
    lv_event_cb_t clicked = nullptr;
    if (pp.key.state == PRINTER_VIEW_NONE) {
        clicked = retry_clicked;
    } else if (message.button != nullptr && printer_setup_screen_ready()) {
        clicked = setup_clicked;
    }
    int icon = pp.key.state == PRINTER_VIEW_NO_WIFI ? ICON_WIFI : pp.key.state == PRINTER_VIEW_NO_REPORT ? ICON_PRINTER : -1;
    printer_message(&pp.c, &message, icon, clicked);
}

static void build_blocks(void)
{
    printer_canvas_t *c = &pp.c;
    bool loading = pp.key.state == PRINTER_VIEW_LOADING;
    if (pp.key.tiles > 0) {
        printer_ready_build(c, pp.key.chamber, &pp.now.progress);
        printer_units_build(c, pp.now.tiles, pp.now.tile_count);
        return;
    }
    layout_rect_t progress = layout_grid(c->bar)->printer_progress;
    if (pp.key.slots == 0 && !loading) {   /* no spools: the progress takes their room */
        progress.h = layout_grid(c->bar)->printer_picture.h;
    }
    printer_print_build(c, progress, &pp.now.progress);
    if (pp.key.slots > 0 || loading) {
        printer_filament_build(c, pp.key.slots, pp.key.header);
    }
    printer_temperatures_build(c, pp.key.chamber);
    if (loading) {
        printer_print_shapes(c);
        printer_filament_shapes(c);
        printer_temperatures_shapes(c);
    }
}

static void build(void)
{
    printer_clear(&pp.c, pp.key.state == PRINTER_VIEW_OFFLINE);
    pp.c.bar = pp.key.bar;
    if (pp.key.state == PRINTER_VIEW_CHOOSE) {
        printer_choose_build(&pp.c, &pp.link);
    } else if (printer_view_has_report(pp.key.state) || pp.key.state == PRINTER_VIEW_LOADING) {
        build_blocks();
    } else {
        build_message();
    }
    printer_show_blocks(&pp.c);
}

static void done_words(char *buf, size_t cap, const store_t *store)
{
    time_rec_t time;
    int minute = -1;
    if (store_read(store, STORE_TIME, &time, sizeof time, pp.now_ms, nullptr)) {
        minute = time_rec_minute(&time);
    }
    home_done_line(buf, cap, minute, (int)pp.rec.remaining_min, pp.settings->v.time_fmt != TIME_FMT_12H, false);
}

static void work_out(printer_view_state_t state, const store_t *store)
{
    char done[40];
    content_t *n = &pp.now;
    done_words(done, sizeof done, store);
    printer_progress(&pp.rec, state, done, &n->progress);
    n->unit_count = printer_units(&pp.rec, n->units);
    n->tile_count = printer_overview(&pp.rec, state, n->tiles);
    pp.last_unit = printer_unit_shown(&pp.rec, n->units, n->unit_count, pp.last_unit);
    if (pp.picked >= n->unit_count || pp.now_ms - pp.picked_ms >= PICKED_MS) {
        pp.picked = -1;
    }
    n->shown = pp.picked >= 0 ? pp.picked : pp.last_unit;
}

static layout_key_t wanted(printer_view_state_t state)
{
    layout_key_t key;
    memset(&key, 0, sizeof key);   /* compared byte by byte, padding included */
    key.state = state;
    key.bar = shell_bar_on(PAGE_PRINTER);
    if (state == PRINTER_VIEW_LOADING) {
        key.chamber = true;   /* the usual layout, until the printer says otherwise */
    } else if (state == PRINTER_VIEW_CHOOSE) {
        key.link_version = pp.link_version;
    } else if (printer_view_has_report(state)) {
        const content_t *n = &pp.now;
        char name[24];
        key.chamber = pp.rec.chamber != PRINTER_NONE;
        key.tiles = (uint8_t)n->tile_count;
        for (int i = 0; i < n->tile_count; i++) {
            key.tile_slots[i] = n->tiles[i].slots;
        }
        if (n->tile_count == 0) {
            printer_unit_name(name, sizeof name, n->units, n->unit_count, n->shown);
            key.header = name[0] != '\0';
            key.look = n->progress.look;
            key.ring = n->progress.ring;
            key.slots = n->shown >= 0 ? n->units[n->shown].slots : 0;
        }
    }
    return key;
}

static void show_page(printer_view_state_t state, const store_t *store)
{
    bool report = printer_view_has_report(state);
    if (report) {
        work_out(state, store);
    } else {
        pp.now = (content_t){};
    }
    layout_key_t key = wanted(state);
    if (!pp.built || memcmp(&key, &pp.key, sizeof key) != 0) {
        pp.key = key;
        pp.built = true;
        build();
    }
    if (!report) {
        return;
    }
    const content_t *n = &pp.now;
    printer_temperatures_refresh(&pp.rec, weather_use_fahrenheit(pp.settings));
    if (n->tile_count > 0) {
        printer_units_refresh(n->tiles, n->tile_count);
        return;
    }
    printer_print_refresh(&pp.rec, state, &n->progress);
    if (n->shown >= 0) {
        bool warning = n->progress.look == PRINTER_LOOK_PAUSED || n->progress.look == PRINTER_LOOK_FAILED;
        printer_filament_refresh(&pp.rec, n->units, n->unit_count, n->shown, warning);
    }
}

/* ---- the title bar ---- */

static void refresh_bar(printer_view_state_t state, uint32_t age_ms)
{
    char note[40] = "";
    printer_alert_note_t alert = {};
    if (state == PRINTER_VIEW_OFFLINE) {
        printer_heard_note(note, sizeof note, age_ms, shell_wifi_lost());
    } else if (state == PRINTER_VIEW_LIVE) {
        printer_alert_note(pp.alerts, (size_t)pp.alert_count, &alert);
    }
    shell_bar_note(PAGE_PRINTER, note, true);
    shell_bar_alert(PAGE_PRINTER, alert.text, alert.notice, alert_tapped);
    shell_bar_name(PAGE_PRINTER, state == PRINTER_VIEW_CHOOSE ? "Choose your printer" : "");
    shell_bar_force(PAGE_PRINTER, state == PRINTER_VIEW_CHOOSE);   /* a step of the setup, like the other setup screens */
}

/* ---- touches ---- */

/* The filament block shows the next unit. */
static void clicked(lv_event_t *e)
{
    (void)e;
    const layout_rect_t at = layout_grid(pp.key.bar)->printer_filament;
    lv_point_t p;
    lv_indev_get_point(lv_indev_active(), &p);
    bool inside = p.x >= at.x && p.x < at.x + at.w && p.y >= at.y && p.y < at.y + at.h;
    if (pp.show != SHOW_PAGE || !pp.built || !inside || pp.key.slots == 0 || pp.now.unit_count < 2) {
        return;
    }
    pp.picked = (pp.now.shown + 1) % pp.now.unit_count;
    pp.picked_ms = pp.now_ms;
}

/* ---- public ---- */

void printer_page_set_picture(const plate_pic_t *pic)
{
    printer_picture_set_source(pic);
}

void printer_page_set_setup(printer_setup_t *setup, const char *url, printer_link_t *link)
{
    printer_setup_screen_set(setup, url, link);
}

void printer_page_build(lv_obj_t *tile, settings_t *settings)
{
    memset(&pp, 0, sizeof pp);
    pp.settings = settings;
    pp.picked = pp.last_unit = -1;
    printer_rec_init(&pp.rec);
    lv_obj_set_scrollable(tile, false);
    lv_obj_set_style_pad_all(tile, 0, 0);
    pp.c.page = block_page_create(tile);
    LV_ASSERT_MSG(pp.c.page != nullptr, "no memory for the Printer page");
    lv_obj_set_clickable(pp.c.page, true);
    lv_obj_add_event_cb(pp.c.page, clicked, LV_EVENT_CLICKED, nullptr);
}

static void read_records(const store_t *store, store_info_t *info)
{
    bool heard = store_info(store, STORE_PRINTER, pp.now_ms, info) && info->src != SRC_NONE;
    if (heard && (!pp.have || info->version != pp.version)) {
        pp.have = store_read(store, STORE_PRINTER, &pp.rec, sizeof pp.rec, pp.now_ms, info);
        pp.version = info->version;
        pp.alert_count = (int)printer_alerts(&pp.rec, pp.alerts, ALERTS_MAX);
    }
    store_info_t link = {};
    bool said = store_info(store, STORE_PRINTER_LINK, pp.now_ms, &link) && link.src != SRC_NONE;
    if (said && (!pp.have_link || link.version != pp.link_version)) {
        pp.saved = pp.saved && link.version == pp.link_version;   /* it has seen the new sign-in */
        pp.have_link = store_read(store, STORE_PRINTER_LINK, &pp.link, sizeof pp.link, pp.now_ms, nullptr);
        pp.link_version = link.version;
    }
}

static printer_view_state_t judge(const store_info_t *info)
{
    pp.saved = pp.saved && pp.now_ms - pp.saved_ms < PRINTER_VIEW_SAVED_MS;
    printer_view_input_t in = {.have_link = pp.have_link, .link = pp.link.state, .heard = pp.have,
                               .freshness = info->src == SRC_LIVE ? info->freshness : REC_STALE,
                               .wifi_lost = shell_wifi_lost(), .just_saved = pp.saved};
    bool waits = printer_view_waits(&in);
    if (waits && !pp.waits) {
        pp.since = pp.now_ms;
    }
    pp.waits = waits;
    in.waited_ms = pp.now_ms - pp.since;
    return printer_view_state(&in);
}

void printer_page_refresh(const store_t *store, uint32_t now_ms)
{
    if (pp.c.page == nullptr) {
        return;
    }
    pp.now_ms = now_ms;
    store_info_t info = {};
    read_records(store, &info);
    printer_view_state_t state = judge(&info);
    bool report = printer_view_has_report(state);
    pp.attention = state == PRINTER_VIEW_OFFLINE || (report && printer_attention(&pp.rec));
    if (pp.show != SHOW_PAGE && shell_page() != PAGE_PRINTER) {
        if (pp.show == SHOW_SETUP) {
            printer_setup_screen_close();
        }
        show_the_page();
    }
    refresh_bar(state, info.age_ms);
    if (pp.built && !lv_obj_is_visible(pp.c.page) && (pp.show != SHOW_PAGE || shell_bar_on(PAGE_PRINTER) == pp.key.bar)) {
        return;   /* brought up to date when it comes on screen; a layout for the other bar at once */
    }
    if (pp.show != SHOW_PAGE) {
        refresh_screen(report);
    }
    if (pp.show == SHOW_PAGE) {
        show_page(state, store);
    }
}

bool printer_page_attention(void)
{
    return pp.attention;
}
