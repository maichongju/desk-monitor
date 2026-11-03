#include "pages.h"

#include "home_page.h"
#include "stocks_page.h"
#include "theme.h"
#include "weather_page.h"

static const struct {
    const char *name;
    const char *icon;
    store_id_t  record;
} PAGES[PAGE_COUNT] = {
    [PAGE_HOME]    = {"Home",    LV_SYMBOL_HOME,    STORE_TIME},
    [PAGE_SYSTEM]  = {"System",  LV_SYMBOL_DRIVE,   STORE_SYS},
    [PAGE_STOCKS]  = {"Stocks",  LV_SYMBOL_SHUFFLE, STORE_STOCKS},
    [PAGE_WEATHER] = {"Weather", LV_SYMBOL_TINT,    STORE_WEATHER},
};

static struct {
    lv_obj_t *state;
    int       shown;      /* 0 until the first refresh */
    uint16_t  version;
} view[PAGE_COUNT];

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

const char *page_icon(page_id_t id)
{
    return id < PAGE_COUNT ? PAGES[id].icon : "";
}

store_id_t page_record(page_id_t id)
{
    return PAGES[id < PAGE_COUNT ? id : 0].record;
}

static lv_obj_t *page_label(lv_obj_t *parent, const lv_font_t *font, lv_color_t color, const char *text)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_label_set_text(l, text);
    return l;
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
    if (id == PAGE_WEATHER) {
        weather_page_build(tile, page_settings);
        return;
    }
    if (id == PAGE_STOCKS) {
        stocks_page_build(tile, page_settings);
        return;
    }
    lv_obj_t *icon = page_label(tile, FONT_ICON, COL_DIM, PAGES[id].icon);
    lv_obj_align(icon, LV_ALIGN_CENTER, 0, -64);
    lv_obj_t *name = page_label(tile, FONT_TEXT, COL_TEXT, PAGES[id].name);
    lv_obj_align(name, LV_ALIGN_CENTER, 0, 0);
    view[id].state = page_label(tile, FONT_LABEL, COL_DIM, "");
    lv_obj_align(view[id].state, LV_ALIGN_CENTER, 0, 40);
    view[id].shown = 0;
}

/* Never received is "Loading" (design.md section 5), not an error and not a zero. */
static void describe(const store_info_t *info, const char **text, lv_color_t *color)
{
    if (info->src == SRC_NONE) {
        *text = "Loading";
        *color = COL_DIM;
        return;
    }
    switch (info->freshness) {
    case REC_FRESH:
        *text = "Live";
        *color = COL_ACCENT;
        break;
    case REC_STALE:
        *text = "Stale";
        *color = COL_WARN;
        break;
    case REC_OFFLINE:
        *text = "Offline";
        *color = COL_DIM;
        break;
    }
}

void page_refresh(page_id_t id, const store_t *store, uint32_t now_ms)
{
    if (id == PAGE_HOME) {
        home_page_refresh(store, now_ms);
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
    if (id >= PAGE_COUNT || view[id].state == nullptr) {
        return;
    }
    store_info_t info;
    if (!store_info(store, PAGES[id].record, now_ms, &info)) {
        return;
    }
    /* Distinct per (source, freshness) so a change of either redraws. */
    int key = info.src == SRC_NONE ? 1 : 2 + (int)info.freshness + 3 * (info.src == SRC_CACHED);
    if (key == view[id].shown && info.version == view[id].version) {
        return;
    }
    view[id].shown = key;
    view[id].version = info.version;
    const char *text;
    lv_color_t color;
    describe(&info, &text, &color);
    lv_label_set_text(view[id].state, text);
    lv_obj_set_style_text_color(view[id].state, color, 0);
}
