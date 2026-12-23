#include "pages.h"

#include "flights_page.h"
#include "home_page.h"
#include "printer_page.h"
#include "stocks_page.h"
#include "system_page.h"
#include "usage_page.h"
#include "weather_page.h"

static const struct {
    const char *name;
    store_id_t  record;
} PAGES[PAGE_COUNT] = {
    [PAGE_HOME]    = {"Home", STORE_WEATHER},
    [PAGE_SYSTEM]  = {"System", STORE_SYS},
    [PAGE_STOCKS]  = {"Stocks", STORE_STOCKS},
    [PAGE_WEATHER] = {"Weather", STORE_WEATHER},
    [PAGE_FLIGHTS] = {"Flights", STORE_FLIGHTS},
    [PAGE_PRINTER] = {"Printer", STORE_PRINTER},
    [PAGE_USAGE]   = {"AI usage", STORE_USAGE},
};

static settings_t *page_settings;
static rec_watch_t page_feeds[PAGES_FEED_COUNT];

void pages_init(settings_t *settings)
{
    page_settings = settings;
}

void pages_set_fetching(pages_feed_t feed, bool fetching, uint32_t now_ms)
{
    if (feed < PAGES_FEED_COUNT) {
        rec_watch_set(&page_feeds[feed], fetching, now_ms);
    }
}

bool pages_attention(uint32_t now_ms)
{
    const bool flagged[PAGES_FEED_COUNT] = {
        [PAGES_FEED_WEATHER] = weather_page_attention(),
        [PAGES_FEED_STOCKS]  = stocks_page_attention(),
        [PAGES_FEED_FLIGHTS] = flights_page_attention(),
    };
    bool dot = printer_page_attention();   /* the printer link is never paused */
    for (int i = 0; i < PAGES_FEED_COUNT; i++) {
        bool counts = rec_watch_counts(&page_feeds[i], now_ms);   /* asked every time, so the grace time is noticed */
        dot = dot || (flagged[i] && counts);
    }
    return dot;
}

const char *page_name(page_id_t id)
{
    return id < PAGE_COUNT ? PAGES[id].name : "?";
}

store_id_t page_record(page_id_t id)
{
    return PAGES[id < PAGE_COUNT ? id : 0].record;
}

page_id_t page_of_setting(settings_page_t page)
{
    static const page_id_t IDS[SETTINGS_PAGE_COUNT] = {
        [SETTINGS_PAGE_SYSTEM] = PAGE_SYSTEM,   [SETTINGS_PAGE_WEATHER] = PAGE_WEATHER, [SETTINGS_PAGE_STOCKS] = PAGE_STOCKS,
        [SETTINGS_PAGE_PRINTER] = PAGE_PRINTER, [SETTINGS_PAGE_FLIGHTS] = PAGE_FLIGHTS, [SETTINGS_PAGE_USAGE] = PAGE_USAGE,
    };
    return page < SETTINGS_PAGE_COUNT ? IDS[page] : PAGE_COUNT;
}

void pages_arrange(lv_obj_t *const tiles[PAGE_COUNT], lv_dir_t swipes[PAGE_COUNT])
{
    settings_page_t order[SETTINGS_PAGE_COUNT];
    page_id_t shown[PAGE_COUNT] = {PAGE_HOME}, hidden[PAGE_COUNT];
    int n = 1, out = 0;
    settings_page_list(page_settings, order);
    for (int i = 0; i < SETTINGS_PAGE_COUNT; i++) {
        if (settings_page_hidden(page_settings, order[i])) {
            hidden[out++] = page_of_setting(order[i]);
        } else {
            shown[n++] = page_of_setting(order[i]);
        }
    }
    for (int i = 0; i < n; i++) {
        lv_obj_set_pos(tiles[shown[i]], lv_pct(i * 100), 0);
        swipes[shown[i]] = (lv_dir_t)((i > 0 ? LV_DIR_LEFT : 0) | (i < n - 1 ? LV_DIR_RIGHT : 0));
    }
    for (int i = 0; i < out; i++) {
        lv_obj_set_pos(tiles[hidden[i]], lv_pct((n + 1 + i) * 100), 0);
        swipes[hidden[i]] = LV_DIR_NONE;
    }
}

void page_build(page_id_t id, lv_obj_t *tile)
{
    if (id >= PAGE_COUNT) {
        return;
    }
    if (id == PAGE_HOME) {
        home_page_build(tile, page_settings);
        return;
    }
    if (id == PAGE_SYSTEM) {
        system_page_build(tile, page_settings);
        return;
    }
    if (id == PAGE_WEATHER) {
        weather_page_build(tile, page_settings);
        return;
    }
    if (id == PAGE_STOCKS) {
        stocks_page_build(tile, page_settings);
        return;
    }
    if (id == PAGE_FLIGHTS) {
        flights_page_build(tile, page_settings);
        return;
    }
    if (id == PAGE_PRINTER) {
        printer_page_build(tile, page_settings);
        return;
    }
    if (id == PAGE_USAGE) {
        usage_page_build(tile, page_settings);
        return;
    }
}

void page_refresh(page_id_t id, const store_t *store, uint32_t now_ms)
{
    if (id == PAGE_HOME) {
        home_page_refresh(store, now_ms);
        return;
    }
    if (id == PAGE_SYSTEM) {
        system_page_refresh(store, now_ms);
        return;
    }
    if (id == PAGE_WEATHER) {
        weather_page_refresh(store, now_ms);
        return;
    }
    if (id == PAGE_STOCKS) {
        stocks_page_refresh(store, now_ms);
        return;
    }
    if (id == PAGE_FLIGHTS) {
        flights_page_refresh(store, now_ms);
        return;
    }
    if (id == PAGE_PRINTER) {
        printer_page_refresh(store, now_ms);
        return;
    }
    if (id == PAGE_USAGE) {
        usage_page_refresh(store, now_ms);
        return;
    }
}
