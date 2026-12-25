/* Pages and About, two categories of Settings. The order of the pages, and which of them a swipe finds; shell.c follows at
 * once. */
#include "settings_blocks.h"
#include "text.h"

#include <string.h>

#include "settings_view.h"
#include "version.h"

static const char *const NAMES[SETTINGS_PAGE_COUNT] = {
    [SETTINGS_PAGE_SYSTEM] = "System",   [SETTINGS_PAGE_WEATHER] = "Weather", [SETTINGS_PAGE_STOCKS] = "Stocks",
    [SETTINGS_PAGE_PRINTER] = "Printer", [SETTINGS_PAGE_FLIGHTS] = "Flights", [SETTINGS_PAGE_USAGE] = "AI usage",
};

static struct {
    lv_obj_t       *top_bar;
    settings_page_t order[SETTINGS_PAGE_COUNT];
    lv_obj_t       *shown[SETTINGS_PAGE_COUNT];   /* the switches, row by row */
} pg;

static void move(lv_event_t *e, int by)
{
    int place = (int)(intptr_t)lv_event_get_user_data(e);
    if (settings_view_move_page(pg.order, place, by)) {
        settings_set(settings_shown(), "pg.order", settings_pack_pages(pg.order), lv_tick_get());
    }
}

static void up_clicked(lv_event_t *e)
{
    move(e, -1);
}

static void down_clicked(lv_event_t *e)
{
    move(e, 1);
}

static void switched(lv_event_t *e)
{
    int place = (int)(intptr_t)lv_event_get_user_data(e);
    int32_t bit = 1 << pg.order[place], hidden = settings_shown()->v.page_hidden;
    hidden = controls_switch_on(pg.shown[place]) ? hidden & ~bit : hidden | bit;
    settings_set(settings_shown(), "pg.hide", hidden, lv_tick_get());
}

static void top_bar_switched(lv_event_t *e)
{
    (void)e;
    settings_set(settings_shown(), "pg.bar", controls_switch_on(pg.top_bar), lv_tick_get());
}

static void add_arrow(lv_obj_t *row, int place, icon_t icon, lv_event_cb_t clicked, bool works)
{
    lv_obj_t *arrow = controls_button(controls_row_slot(row), CONTROLS_NORMAL, (int)icon, nullptr);
    lv_obj_add_event_cb(arrow, clicked, LV_EVENT_CLICKED, (void *)(intptr_t)place);
    if (!works) {
        controls_button_disable(arrow);
    }
}

static void build_pages(lv_obj_t *pane)
{
    settings_page_list(settings_shown(), pg.order);
    lv_obj_t *bar = settings_row(pane, "Top bar", "Name and time above each page");
    pg.top_bar = controls_switch(controls_row_slot(bar), settings_shown()->v.top_bar != 0);
    lv_obj_add_event_cb(pg.top_bar, top_bar_switched, LV_EVENT_VALUE_CHANGED, nullptr);
    (void)settings_row(pane, "Swipe left and right", "A page that is off still opens with a swipe up");
    for (int i = 0; i < SETTINGS_PAGE_COUNT; i++) {
        lv_obj_t *row = settings_row(pane, NAMES[pg.order[i]], nullptr);
        add_arrow(row, i, ICON_UPL, up_clicked, i > 0);
        add_arrow(row, i, ICON_DOWN, down_clicked, i < SETTINGS_PAGE_COUNT - 1);
        pg.shown[i] = controls_switch(controls_row_slot(row), !settings_page_hidden(settings_shown(), pg.order[i]));
        lv_obj_add_event_cb(pg.shown[i], switched, LV_EVENT_VALUE_CHANGED, (void *)(intptr_t)i);
    }
}

static void pages_changed(const char *key)
{
    if (strcmp(key, "pg.order") == 0) {
        settings_pane_redraw();
    } else if (strcmp(key, "pg.bar") == 0) {
        controls_switch_set(pg.top_bar, settings_shown()->v.top_bar != 0);
    } else if (strcmp(key, "pg.hide") == 0) {
        for (int i = 0; i < SETTINGS_PAGE_COUNT; i++) {
            controls_switch_set(pg.shown[i], !settings_page_hidden(settings_shown(), pg.order[i]));
        }
    }
}

const settings_pane_t SETTINGS_PANE_PAGES = {.build = build_pages, .changed = pages_changed};

/* ---- About ---- */

static lv_obj_t *about_card;

/* The card is found some seconds after the start. */
static void about_refresh(void)
{
    char card[40];
    settings_card_text(card, sizeof card);
    text_set(about_card, card);
}

static void build_about(lv_obj_t *pane)
{
    const char *address = settings_wifi_address();
    (void)settings_value(settings_row(pane, "Web page", nullptr), "dashboard.local");
    (void)settings_value(settings_row(pane, "Address", nullptr), address != nullptr ? address : "--");
    (void)settings_value(settings_row(pane, "Version", nullptr), DASH_VERSION);
    char card[40];
    settings_card_text(card, sizeof card);
    about_card = settings_value(settings_row(pane, "SD card", nullptr), card);
    (void)settings_value(settings_row(pane, "Weather data", nullptr), "Open-Meteo.com, CC BY 4.0");
    (void)settings_value(settings_row(pane, "Flight data", nullptr), "adsb.fi and adsbdb.com");
}

const settings_pane_t SETTINGS_PANE_ABOUT = {.build = build_about, .refresh = about_refresh};
