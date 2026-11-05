#include "pages.h"

#include "home_page.h"
#include "stocks_page.h"
#include "system_page.h"
#include "weather_page.h"
#ifdef DASH_DEV_BUILD
#include "dev_page.h"
#endif

static const struct {
    const char *name;
    store_id_t  record;
} PAGES[PAGE_COUNT] = {
    [PAGE_HOME]    = {"Home", STORE_TIME},
    [PAGE_SYSTEM]  = {"System", STORE_SYS},
    [PAGE_STOCKS]  = {"Stocks", STORE_STOCKS},
    [PAGE_WEATHER] = {"Weather", STORE_WEATHER},
#ifdef DASH_DEV_BUILD
    [PAGE_DEV]     = {"Developer", STORE_DEV},
#endif
};

static settings_t *page_settings;

void pages_init(settings_t *settings)
{
    page_settings = settings;
}

bool pages_attention(void)
{
    return weather_page_attention() || stocks_page_attention();
}

const char *page_name(page_id_t id)
{
    return id < PAGE_COUNT ? PAGES[id].name : "?";
}

store_id_t page_record(page_id_t id)
{
    return PAGES[id < PAGE_COUNT ? id : 0].record;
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
#ifdef DASH_DEV_BUILD
    if (id == PAGE_DEV) {
        dev_page_build(tile);
        return;
    }
#endif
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
#ifdef DASH_DEV_BUILD
    if (id == PAGE_DEV) {
        dev_page_refresh(store, now_ms);
        return;
    }
#endif
}
