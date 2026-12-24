#include "settings.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    const char *key;      /* at most HAL_KV_KEY_MAX characters */
    size_t      offset;
    int32_t     min, max, def;
    bool (*valid)(int32_t);   /* a rule the range cannot say; nullptr = none */
} key_def_t;

#define KEY(name, field, lo, hi, d) { name, offsetof(settings_values_t, field), lo, hi, d, nullptr }

/* System, Weather, Stocks, Printer, AI usage, Flights. */
#define PAGE_ORDER_DEFAULT 0x453210

/* The first `count` pages, each exactly once. */
static bool order_of(int32_t v, int count)
{
    unsigned seen = 0;
    for (int i = 0; i < count; i++) {
        int page = (v >> (4 * i)) & 0xF;
        if (page >= count || (seen & (1u << page))) {
            return false;
        }
        seen |= 1u << page;
    }
    return (v >> (4 * count)) == 0;
}

/* An order saved, or sent by an editor, from before there was an AI usage page gets it after Printer. */
static int32_t page_order_full(int32_t v)
{
    if (!order_of(v, SETTINGS_PAGE_USAGE)) {
        return v;
    }
    int32_t out = 0;
    int     at = 0;
    for (int i = 0; i < SETTINGS_PAGE_USAGE; i++) {
        int32_t page = (v >> (4 * i)) & 0xF;
        out |= page << (4 * at++);
        if (page == SETTINGS_PAGE_PRINTER) {
            out |= (int32_t)SETTINGS_PAGE_USAGE << (4 * at++);
        }
    }
    return out;
}

/* Every page exactly once. */
static bool page_order_valid(int32_t v)
{
    return order_of(page_order_full(v), SETTINGS_PAGE_COUNT);
}

static bool log_size_valid(int32_t v)
{
    return v == 1 || v == 5 || v == 20 || v == 100;
}

/* Defaults are starting values; sleep_s and brightness are tuned on the real device. */
static const key_def_t keys[] = {
    KEY("disp.bright", brightness,  5, 100, 80),
    KEY("disp.sleep",  sleep_s,     0, 3600, 300),
    KEY("time.fmt",    time_fmt,    TIME_FMT_AUTO, TIME_FMT_12H, TIME_FMT_AUTO),
    KEY("u.temp",      temp_unit,   TEMP_AUTO, TEMP_F, TEMP_AUTO),
    KEY("u.wind",      wind_unit,   WIND_AUTO, WIND_MPH, WIND_AUTO),
    KEY("focus.mins",  focus_mins,  5, 120, 25),
    /* The hours of the night and of the bedside clock: screen_power.c. */
    KEY("disp.autooff", auto_off,   0, 1, 1),
    KEY("disp.off_from", off_from,  0, 1439, 0),
    KEY("disp.off_to", off_to,      0, 1439, 360),
    KEY("home.bed",    bed_on,      0, 1, 1),
    KEY("home.bed_from", bed_from,  0, 1439, 1380),
    KEY("home.bed_to", bed_to,      0, 1439, 420),
    KEY("loc.auto",    loc_auto,    0, 1, 1),
    KEY("clk.manual",  clock_manual, 0, 1, 0),
    KEY("st.refresh",  st_refresh,  1, 60, 1),
    KEY("st.ext",      st_ext,      0, 1, 1),
    KEY("fl.units",    fl_units,    0, 1, 0),
    KEY("fl.radius",   fl_radius,   0, 2, 1),
    KEY("home.pc",     home_pc_on,      0, 1, 1),
    KEY("home.stocks", home_stocks_on,  0, 1, 1),
    KEY("home.printer", home_printer_on, 0, 1, 1),
    KEY("home.plane",  home_plane_on,   0, 1, 1),
    KEY("home.ai",     home_usage_on,      0, 1, 1),
    KEY("home.hot",    pc_hot,          0, 2, 1),
    {"pg.order", offsetof(settings_values_t, page_order), 0, 0x555555, PAGE_ORDER_DEFAULT, page_order_valid},
    KEY("pg.hide",     page_hidden,     0, (1 << SETTINGS_PAGE_COUNT) - 1, 0),
    KEY("pg.bar",      top_bar,         0, 1, 1),
    KEY("log.save",    log_save,        0, 1, 1),
    {"log.size", offsetof(settings_values_t, log_mb), 1, 100, 5, log_size_valid},
    KEY("log.all",     log_all,         0, 1, 0),
    KEY("log.detail",  log_detail,      0, 1, 0),
};
#define KEY_COUNT ((int)(sizeof keys / sizeof keys[0]))

static const key_def_t *find(const char *key)
{
    if (!key) {
        return NULL;
    }
    for (int i = 0; i < KEY_COUNT; i++) {
        if (strcmp(keys[i].key, key) == 0) {
            return &keys[i];
        }
    }
    return NULL;
}

static bool accepts(const key_def_t *k, int32_t value)
{
    return value >= k->min && value <= k->max && (k->valid == nullptr || k->valid(value));
}

static int32_t *slot(settings_t *s, const key_def_t *k)
{
    return (int32_t *)((char *)&s->v + k->offset);
}

/* The saved place: text keys plus the coordinates in millionths of a degree (the store has integers). */
#define LOC_SCALE 1'000'000.0

static bool place_valid(const place_info_t *p)
{
    return p->place.name[0] != '\0' && fabs(p->place.latitude) <= 90.0 && fabs(p->place.longitude) <= 180.0;
}

static bool load_place(const hal_kv_t *kv, place_info_t *out)
{
    int32_t lat, lon;
    if (!kv || !kv->get_str || !kv->get_i32 || !kv->get_i32(kv->ctx, "loc.lat", &lat) ||
        !kv->get_i32(kv->ctx, "loc.lon", &lon) ||
        !kv->get_str(kv->ctx, "loc.name", out->place.name, sizeof out->place.name)) {
        return false;
    }
    out->place.latitude = lat / LOC_SCALE;
    out->place.longitude = lon / LOC_SCALE;
    (void)kv->get_str(kv->ctx, "loc.region", out->region, sizeof out->region);
    (void)kv->get_str(kv->ctx, "loc.country", out->country, sizeof out->country);
    (void)kv->get_str(kv->ctx, "loc.cc", out->country_code, sizeof out->country_code);
    return place_valid(out);
}

static bool store_place(const hal_kv_t *kv, const place_info_t *p)
{
    return kv->set_str(kv->ctx, "loc.name", p->place.name) && kv->set_str(kv->ctx, "loc.region", p->region) &&
           kv->set_str(kv->ctx, "loc.country", p->country) && kv->set_str(kv->ctx, "loc.cc", p->country_code) &&
           kv->set_i32(kv->ctx, "loc.lat", (int32_t)lround(p->place.latitude * LOC_SCALE)) &&
           kv->set_i32(kv->ctx, "loc.lon", (int32_t)lround(p->place.longitude * LOC_SCALE));
}

const char *settings_zone(const settings_t *s)
{
    return s->zone;
}

void settings_set_zone(settings_t *s, const char *zone, uint32_t now_ms)
{
    if (zone == nullptr || tz_rule(zone) == nullptr || strlen(zone) >= sizeof s->zone || strcmp(s->zone, zone) == 0) {
        return;
    }
    snprintf(s->zone, sizeof s->zone, "%s", zone);
    if (!s->dirty) {
        s->dirty = true;
        s->dirty_since_ms = now_ms;
    }
}

static bool same_place_info(const place_info_t *a, const place_info_t *b)
{
    return strcmp(a->place.name, b->place.name) == 0 && strcmp(a->region, b->region) == 0 &&
           strcmp(a->country, b->country) == 0 && strcmp(a->country_code, b->country_code) == 0 &&
           a->place.latitude == b->place.latitude && a->place.longitude == b->place.longitude;
}

/* The watchlist: "st.n" symbols in text keys "st.s0" .. "st.s7". */
static const char *const WATCH_DEFAULT[] = {"AAPL", "NVDA", "MSFT", "TSLA", "RY.TO"};

static void load_watch(settings_t *s)
{
    const hal_kv_t *kv = s->kv;
    int32_t n;
    s->watch_count = 0;
    if (kv && kv->get_i32 && kv->get_str && kv->get_i32(kv->ctx, "st.n", &n) && n >= 0 && n <= STOCKS_MAX) {
        for (int i = 0; i < n; i++) {
            char key[HAL_KV_KEY_MAX + 1], sym[STOCK_SYMBOL_MAX];
            snprintf(key, sizeof key, "st.s%d", i);
            if (kv->get_str(kv->ctx, key, sym, sizeof sym) && stocks_symbol_normalize(sym)) {
                snprintf(s->watch[s->watch_count++], STOCK_SYMBOL_MAX, "%s", sym);
            }
        }
        return;
    }
    for (size_t i = 0; i < sizeof WATCH_DEFAULT / sizeof WATCH_DEFAULT[0]; i++) {
        snprintf(s->watch[s->watch_count++], STOCK_SYMBOL_MAX, "%s", WATCH_DEFAULT[i]);
    }
}

static bool store_watch(const hal_kv_t *kv, const settings_t *s)
{
    bool ok = kv->set_i32(kv->ctx, "st.n", s->watch_count);
    for (int i = 0; i < STOCKS_MAX; i++) {
        char key[HAL_KV_KEY_MAX + 1];
        snprintf(key, sizeof key, "st.s%d", i);
        ok = kv->set_str(kv->ctx, key, i < s->watch_count ? s->watch[i] : "") && ok;
    }
    return ok;
}

int settings_watch_count(const settings_t *s)
{
    return s->watch_count;
}

const char *settings_watch_symbol(const settings_t *s, int index)
{
    return index >= 0 && index < s->watch_count ? s->watch[index] : "";
}

void settings_set_watchlist(settings_t *s, const char *const *symbols, size_t count, uint32_t now_ms)
{
    char next[STOCKS_MAX][STOCK_SYMBOL_MAX];
    int n = 0;
    for (size_t i = 0; i < count && n < STOCKS_MAX; i++) {
        char sym[STOCK_SYMBOL_MAX];
        if (strlen(symbols[i]) >= sizeof sym) {
            continue;
        }
        strcpy(sym, symbols[i]);
        if (!stocks_symbol_normalize(sym)) {
            continue;
        }
        bool dup = false;
        for (int k = 0; k < n; k++) {
            dup = dup || strcmp(next[k], sym) == 0;
        }
        if (!dup) {
            strcpy(next[n++], sym);
        }
    }
    bool same = n == s->watch_count;
    for (int i = 0; same && i < n; i++) {
        same = strcmp(next[i], s->watch[i]) == 0;
    }
    if (same) {
        return;
    }
    memcpy(s->watch, next, sizeof next);
    s->watch_count = n;
    if (!s->dirty) {
        s->dirty = true;
        s->dirty_since_ms = now_ms;
    }
    for (int i = 0; i < s->listener_count; i++) {
        s->listeners[i].fn("st.list", s->listeners[i].user);
    }
}

bool settings_get_place(const settings_t *s, place_info_t *out)
{
    if (!s->have_place) {
        return false;
    }
    *out = s->place;
    return true;
}

void settings_set_place(settings_t *s, const place_info_t *place, uint32_t now_ms)
{
    if (!place_valid(place)) {
        return;
    }
    place_info_t clean = *place;   /* what storage would give back: the name and strings cut, the coordinates rounded */
    clean.place.latitude = lround(place->place.latitude * LOC_SCALE) / LOC_SCALE;
    clean.place.longitude = lround(place->place.longitude * LOC_SCALE) / LOC_SCALE;
    if (s->have_place && same_place_info(&s->place, &clean)) {
        return;
    }
    s->place = clean;
    s->have_place = true;
    if (!s->dirty) {
        s->dirty = true;
        s->dirty_since_ms = now_ms;
    }
    for (int i = 0; i < s->listener_count; i++) {
        s->listeners[i].fn("loc.place", s->listeners[i].user);
    }
}

void settings_init(settings_t *s, const hal_kv_t *kv)
{
    memset(s, 0, sizeof *s);
    s->kv = kv;
    s->have_place = load_place(kv, &s->place);
    if (!s->have_place) {
        memset(&s->place, 0, sizeof s->place);
    }
    load_watch(s);
    if (kv && kv->get_str && (!kv->get_str(kv->ctx, "loc.tz", s->zone, sizeof s->zone) || tz_rule(s->zone) == nullptr)) {
        s->zone[0] = '\0';
    }
    for (int i = 0; i < KEY_COUNT; i++) {
        const key_def_t *k = &keys[i];
        int32_t v = k->def;
        if (kv && kv->get_i32) {
            int32_t stored;
            if (kv->get_i32(kv->ctx, k->key, &stored) && accepts(k, stored)) {
                v = stored;
            }
        }
        *slot(s, k) = v;
    }
    s->v.page_order = page_order_full(s->v.page_order);
}

set_result_t settings_set(settings_t *s, const char *key, int32_t value, uint32_t now_ms)
{
    const key_def_t *k = find(key);
    if (!k) {
        return SET_UNKNOWN_KEY;
    }
    if (!accepts(k, value)) {
        return SET_BAD_VALUE;
    }
    int32_t *p = slot(s, k);
    if (p == &s->v.page_order) {
        value = page_order_full(value);
    }
    if (*p == value) {
        return SET_OK;
    }
    *p = value;
    if (!s->dirty) {
        s->dirty = true;
        s->dirty_since_ms = now_ms;
    }
    for (int i = 0; i < s->listener_count; i++) {
        s->listeners[i].fn(k->key, s->listeners[i].user);
    }
    return SET_OK;
}

bool settings_value_ok(const char *key, int32_t value)
{
    const key_def_t *k = find(key);
    return k != nullptr && accepts(k, value);
}

int settings_pc_hot_degrees(const settings_t *s)
{
    return 80 + 5 * (int)s->v.pc_hot;
}

void settings_page_list(const settings_t *s, settings_page_t out[SETTINGS_PAGE_COUNT])
{
    int32_t v = page_order_valid(s->v.page_order) ? page_order_full(s->v.page_order) : PAGE_ORDER_DEFAULT;
    for (int i = 0; i < SETTINGS_PAGE_COUNT; i++) {
        out[i] = (settings_page_t)((v >> (4 * i)) & 0xF);
    }
}

int32_t settings_pack_pages(const settings_page_t order[SETTINGS_PAGE_COUNT])
{
    int32_t v = 0;
    for (int i = 0; i < SETTINGS_PAGE_COUNT; i++) {
        v |= (int32_t)order[i] << (4 * i);
    }
    return v;
}

bool settings_page_hidden(const settings_t *s, settings_page_t page)
{
    return page < SETTINGS_PAGE_COUNT && (s->v.page_hidden & (1 << page)) != 0;
}

bool settings_get(const settings_t *s, const char *key, int32_t *out)
{
    const key_def_t *k = find(key);
    if (!k) {
        return false;
    }
    *out = *(const int32_t *)((const char *)&s->v + k->offset);
    return true;
}

bool settings_subscribe(settings_t *s, settings_listener_t fn, void *user)
{
    if (!fn || s->listener_count >= SETTINGS_MAX_LISTENERS) {
        return false;
    }
    s->listeners[s->listener_count].fn = fn;
    s->listeners[s->listener_count].user = user;
    s->listener_count++;
    return true;
}

bool settings_flush(settings_t *s)
{
    if (!s->dirty) {
        return true;
    }
    if (!s->kv || !s->kv->set_i32 || !s->kv->commit) {
        s->dirty = false;
        return true;
    }
    bool ok = true;
    for (int i = 0; i < KEY_COUNT; i++) {
        ok = s->kv->set_i32(s->kv->ctx, keys[i].key, *slot(s, &keys[i])) && ok;
    }
    if (s->have_place && s->kv->set_str) {
        ok = store_place(s->kv, &s->place) && ok;
    }
    if (s->kv->set_str && s->zone[0] != '\0') {
        ok = s->kv->set_str(s->kv->ctx, "loc.tz", s->zone) && ok;
    }
    if (s->kv->set_str) {
        ok = store_watch(s->kv, s) && ok;
    }
    ok = s->kv->commit(s->kv->ctx) && ok;
    if (ok) {
        s->dirty = false;
    }
    return ok;
}

void settings_tick(settings_t *s, uint32_t now_ms)
{
    if (s->dirty && (uint32_t)(now_ms - s->dirty_since_ms) >= SETTINGS_SAVE_DELAY_MS) {
        if (!settings_flush(s)) {
            s->dirty_since_ms = now_ms;   /* retry after another delay */
        }
    }
}

int settings_key_count(void)
{
    return KEY_COUNT;
}

const char *settings_key_name(int index)
{
    return (index >= 0 && index < KEY_COUNT) ? keys[index].key : NULL;
}

bool settings_key_range(const char *key, int32_t *min, int32_t *max, int32_t *def)
{
    const key_def_t *k = find(key);
    if (!k) {
        return false;
    }
    *min = k->min;
    *max = k->max;
    *def = k->def;
    return true;
}
