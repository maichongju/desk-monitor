#include "weather_page.h"

#include <stdio.h>
#include <string.h>

#include "clockfmt.h"
#include "glyph.h"
#include "place/place.h"
#include "theme.h"
#include "layout.h"
#include "weather/weather.h"
#include "weather/weather_layout.h"

/* Geometry inside the tile (LAYOUT_SCREEN_W x 412, the area under the top bar). The mockup is LAYOUT_SCREEN_W x 452 with a
 * 40 px bar, a 36 px side margin and two columns 4.4 : 7.6. */
constexpr int LEFT_W = 409;
constexpr int RIGHT_X = 513;
constexpr int RIGHT_W = 731;
constexpr int TOP_Y = LAYOUT_EDGE;
constexpr int HERO_Y = 44;
constexpr int HERO_H = 168;
constexpr int GLYPH_COL_W = 152;
constexpr int ZONE_Y = 210;
constexpr int CELL_H = 64;           /* three rows end 10 px above the bottom of the tile, like the top gap */
constexpr int HOURS_H = 153;
constexpr int PICKER_H = LAYOUT_CONTENT_H;
constexpr lv_opa_t LINE_OPA = 31;    /* the mockup's white at 12 percent, so lines work on every tint */
constexpr lv_opa_t TRACK_OPA = 26;   /* 10 percent */
constexpr int LOADING_MS = 20'000;   /* nothing received for this long since start: show the offline state */

typedef enum : uint8_t { LOADING, OFFLINE_EMPTY, LIVE, STALE } state_t;

typedef struct {
    uint16_t version;
    uint8_t  state;
    uint32_t age_min;
    uint8_t  units;
    int32_t  rows[WL_ROWS];
    bool     edit;
    int8_t   sel_row, sel_col;
} signature_t;

static struct {
    settings_t   *settings;
    lv_obj_t     *tile;   /* full height, carries the background so it also shows behind the top bar */
    lv_obj_t     *root;   /* the LAYOUT_SCREEN_W x 412 area under the top bar; everything is placed inside it */
    lv_obj_t     *pin, *city, *age_row, *age_text, *done, *cancel;
    uint16_t      snapshot[WL_ROWS];   /* the layout when edit mode was entered, for Cancel */
    lv_obj_t     *hero, *temp, *unit, *feels_row, *feels_text, *glyph, *cond;
    lv_obj_t     *zone, *hit;
    lv_obj_t     *right, *hours, *rule, *days;
    lv_obj_t     *picker;
    lv_obj_t     *skeleton, *loading_text;
    signature_t   last;
    bool          have_last;
    state_t       state;
    bool          edit;
    int           sel_row, sel_col;
    bool          shown_edit;   /* what the last render drew, to tell which parts changed */
    int           shown_row, shown_col;
    lv_obj_t     *sel_frame;    /* the selected block's frame, set by build_zone */
    weather_rec_t rec;          /* what is on screen, kept for the picker's previews */
    bool          fahrenheit, mph, h12;
} wp;

/* ---- small helpers ---- */

constexpr uint32_t FADE_MS = 180;

static void exec_opa(void *var, int32_t v)
{
    lv_obj_set_style_opa(var, (lv_opa_t)v, 0);
}

/* Opacity from `from` to `to`; with from < 0 it starts at what the object has now. A running fade on
 * the object is replaced. */
static void fade(lv_obj_t *o, int from, lv_opa_t to)
{
    lv_anim_delete(o, exec_opa);
    lv_opa_t now = lv_obj_get_style_opa(o, LV_PART_MAIN);
    lv_obj_set_style_opa(o, to, 0);   /* the final state, in case the animation never runs */
    if (from == to || (from < 0 && now == to)) {
        return;
    }
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, o);
    lv_anim_set_exec_cb(&a, exec_opa);
    lv_anim_set_values(&a, from < 0 ? now : from, to);
    lv_anim_set_duration(&a, FADE_MS);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_start(&a);
}

/* Set the opacity at once, or fade to it when `animate`. */
static void set_opa(lv_obj_t *o, lv_opa_t to, bool animate)
{
    if (animate) {
        fade(o, -1, to);
    } else {
        lv_anim_delete(o, exec_opa);
        lv_obj_set_style_opa(o, to, 0);
    }
}

static lv_obj_t *box(lv_obj_t *parent, int x, int y, int w, int h)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_clickable(o, false);
    lv_obj_set_scrollable(o, false);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    return o;
}

static lv_obj_t *row_box(lv_obj_t *parent, int gap)
{
    lv_obj_t *o = box(parent, 0, 0, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(o, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(o, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(o, gap, 0);
    return o;
}

static lv_obj_t *text(lv_obj_t *parent, const lv_font_t *font, lv_color_t color, const char *s)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_label_set_text(l, s);
    return l;
}

static lv_obj_t *icon(lv_obj_t *parent, icon_t id, int px, lv_color_t color)
{
    lv_obj_t *img = lv_image_create(parent);
    lv_image_set_src(img, px == 24 ? icons_24[id] : icons_20[id]);
    lv_obj_set_style_image_recolor(img, color, 0);
    lv_obj_set_style_image_recolor_opa(img, LV_OPA_COVER, 0);
    return img;
}

static lv_obj_t *skeleton_shape(lv_obj_t *parent, int x, int y, int w, int h, bool round)
{
    lv_obj_t *o = box(parent, x, y, w, h);
    lv_obj_set_style_bg_color(o, COL_TEXT, 0);
    lv_obj_set_style_bg_opa(o, LINE_OPA, 0);
    lv_obj_set_style_radius(o, round ? LV_RADIUS_CIRCLE : 8, 0);
    return o;
}

/* Minutes after midnight as "14:05" or "2:05 PM"; "--" when missing. */
static void clock_text(char *buf, size_t n, opt_i16_t minute, bool h12)
{
    if (!minute.valid) {
        snprintf(buf, n, "--");
        return;
    }
    char t[16], suffix[4];
    clockfmt_time(t, sizeof t, suffix, sizeof suffix, minute.v / 60, minute.v % 60, !h12);
    snprintf(buf, n, suffix[0] != '\0' ? "%s %s" : "%s", t, suffix);
}

static void hour_text(char *buf, size_t n, opt_i16_t minute, bool h12)
{
    if (!minute.valid) {
        snprintf(buf, n, "--");
    } else if (h12) {
        int h = minute.v / 60;
        snprintf(buf, n, "%d %s", h % 12 == 0 ? 12 : h % 12, h < 12 ? "AM" : "PM");
    } else {
        snprintf(buf, n, "%02d:00", minute.v / 60);
    }
}

static void degrees_text(char *buf, size_t n, opt_i16_t tenths)
{
    if (tenths.valid) {
        snprintf(buf, n, "%d\xC2\xB0", weather_degrees(tenths.v, wp.fahrenheit));
    } else {
        snprintf(buf, n, "--");
    }
}

/* ---- blocks of the editable zone ---- */

static lv_obj_t *block_view(lv_obj_t *parent, wl_block_t b, const weather_rec_t *w)
{
    char s[40];
    lv_obj_t *row = row_box(parent, 4);
    switch (b) {
    case WL_HIGH_LOW:
        icon(row, ICON_AUP, 20, COL_WARN);
        degrees_text(s, sizeof s, w->high);
        text(row, FONT_LABEL, COL_TEXT, s);
        lv_obj_t *dn = icon(row, ICON_ADN, 20, COL_COOL);
        lv_obj_set_style_margin_left(dn, 8, 0);
        degrees_text(s, sizeof s, w->low);
        text(row, FONT_LABEL, COL_TEXT, s);
        break;
    case WL_SUN: {
        bool night = w->is_day.valid && w->is_day.v == 0;
        if (!night) {
            icon(row, ICON_SUNRISE, 20, COL_TEXT);
            clock_text(s, sizeof s, w->sunrise, wp.h12);
            text(row, FONT_LABEL, COL_TEXT, s);
            lv_obj_t *set = icon(row, ICON_SUNSET, 20, COL_TEXT);
            lv_obj_set_style_margin_left(set, 8, 0);
            clock_text(s, sizeof s, w->sunset, wp.h12);
            text(row, FONT_LABEL, COL_TEXT, s);
        } else {   /* after dark only the next sunrise */
            icon(row, ICON_SUNRISE, 20, COL_TEXT);
            clock_text(s, sizeof s, w->next_sunrise, wp.h12);
            text(row, FONT_LABEL, COL_TEXT, s);
        }
        break;
    }
    case WL_MOON:
        icon(row, ICON_MOONRISE, 20, COL_TEXT);
        clock_text(s, sizeof s, w->moonrise, wp.h12);
        text(row, FONT_LABEL, COL_TEXT, s);
        lv_obj_t *ms = icon(row, ICON_MOONSET, 20, COL_TEXT);
        lv_obj_set_style_margin_left(ms, 8, 0);
        clock_text(s, sizeof s, w->moonset, wp.h12);
        text(row, FONT_LABEL, COL_TEXT, s);
        break;
    case WL_RAIN:
        icon(row, ICON_DROP, 20, COL_COOL);
        if (w->rain.valid) {
            snprintf(s, sizeof s, "%d%%", w->rain.v);
        } else {
            snprintf(s, sizeof s, "--");
        }
        text(row, FONT_LABEL, COL_COOL, s);
        break;
    case WL_UV: {
        lv_color_t c = COL_OK;
        if (w->uv.valid) {
            weather_uv_band_t band = weather_uv_band(w->uv.v);
            c = band == WEATHER_UV_HIGH ? COL_HOT : band == WEATHER_UV_MODERATE ? COL_WARN : COL_OK;
            snprintf(s, sizeof s, "UV %d", w->uv.v);
        } else {
            snprintf(s, sizeof s, "UV --");
        }
        icon(row, ICON_SUNUV, 20, c);
        text(row, FONT_LABEL, c, s);
        break;
    }
    case WL_AIR: {
        lv_color_t c = COL_OK;
        if (w->aqi.valid) {
            weather_aqi_band_t band = weather_aqi_band(w->aqi.v);
            c = band == WEATHER_AQI_POOR ? COL_HOT : band == WEATHER_AQI_MODERATE ? COL_WARN : COL_OK;
            snprintf(s, sizeof s, "%d", w->aqi.v);
        } else {
            c = COL_TEXT;
            snprintf(s, sizeof s, "--");
        }
        icon(row, ICON_AIR, 20, c);
        text(row, FONT_LABEL, c, s);
        break;
    }
    case WL_WIND:
        icon(row, ICON_WIND, 20, COL_TEXT);
        if (w->wind.valid) {
            snprintf(s, sizeof s, "%d %s %s", weather_speed(w->wind.v, wp.mph), wp.mph ? "mph" : "km/h",
                     w->wind_from.valid ? weather_compass(w->wind_from.v) : "");
        } else {
            snprintf(s, sizeof s, "--");
        }
        text(row, FONT_LABEL, COL_TEXT, s);
        break;
    default:
        break;
    }
    return row;
}

static void cell_xy(int row, int col, int *x, int *y)
{
    *x = LAYOUT_MARGIN + col * LEFT_W / WL_COLS;
    *y = ZONE_Y + row * CELL_H;
}

static void zone_event(lv_event_t *e);

static void build_zone(const wl_layout_t *layout, const weather_rec_t *w)
{
    lv_obj_clean(wp.zone);
    wp.sel_frame = nullptr;
    wp.hit = box(wp.zone, 0, 0, LEFT_W, WL_ROWS * CELL_H);
    lv_obj_set_clickable(wp.hit, true);
    lv_obj_add_event_cb(wp.hit, zone_event, LV_EVENT_ALL, nullptr);

    for (int r = 0; r < WL_ROWS; r++) {
        int next_col = 0;   /* live view: visible blocks pack to the left */
        for (int c = 0; c < WL_COLS; c++) {
            wl_block_t b = layout->start[r][c];
            if (b == WL_NONE) {
                continue;
            }
            int cells = wl_width(b);
            int at = c;
            if (!wp.edit) {
                if (!wl_visible(b, w)) {
                    continue;
                }
                at = next_col;
                next_col += cells;
            }
            int x, y;
            cell_xy(r, at, &x, &y);
            int bx = x - LAYOUT_MARGIN, by = y - ZONE_Y;
            lv_obj_t *frame = box(wp.zone, bx, by + 1, cells * LEFT_W / WL_COLS - 2, CELL_H - 2);
            lv_obj_set_flex_flow(frame, LV_FLEX_FLOW_ROW);
            lv_obj_set_flex_align(frame, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
            lv_obj_set_style_pad_left(frame, 4, 0);
            if (wp.edit) {
                int sc;
                bool selected = wp.sel_row == r && wl_at(layout, r, wp.sel_col, &sc) == b && sc == c;
                lv_obj_set_style_border_width(frame, selected ? 2 : 1, 0);
                lv_obj_set_style_border_color(frame, selected ? COL_COOL : lv_color_hex(0x8892A8), 0);
                lv_obj_set_style_border_opa(frame, selected ? LV_OPA_COVER : LV_OPA_60, 0);
                lv_obj_set_style_radius(frame, 4, 0);
                if (selected) {
                    lv_obj_set_style_bg_color(frame, COL_COOL, 0);
                    lv_obj_set_style_bg_opa(frame, LV_OPA_10, 0);
                    wp.sel_frame = frame;
                }
            }
            lv_obj_t *view = block_view(frame, b, w);
            (void)view;
        }
    }
    if (wp.edit) {   /* the selected slot, when it is an empty cell */
        wl_block_t at = wl_at(layout, wp.sel_row, wp.sel_col, nullptr);
        if (at == WL_NONE) {
            int x, y;
            cell_xy(wp.sel_row, wp.sel_col, &x, &y);
            lv_obj_t *slot = box(wp.zone, x - LAYOUT_MARGIN + 3, y - ZONE_Y + 3, LEFT_W / WL_COLS - 6, CELL_H - 6);
            lv_obj_set_style_border_width(slot, 2, 0);
            lv_obj_set_style_border_color(slot, COL_COOL, 0);
            lv_obj_set_style_radius(slot, 4, 0);
            wp.sel_frame = slot;
        }
    }
}

/* ---- picker ---- */

static void pick_event(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    wl_block_t b = (wl_block_t)(uintptr_t)lv_event_get_user_data(e);
    wl_layout_t layout = wl_load(wp.settings);
    if (wl_place(&layout, wp.sel_row, wp.sel_col, b)) {
        wl_save(wp.settings, &layout, lv_tick_get());
    }
}

static void build_picker(const wl_layout_t *layout, const weather_rec_t *w)
{
    lv_obj_clean(wp.picker);
    int cur_start;
    wl_block_t cur = wl_at(layout, wp.sel_row, wp.sel_col, &cur_start);
    constexpr int GAP = 14;
    constexpr int TILE_H = 112;
    int tile_w = (RIGHT_W - GAP - 2 * GAP) / 3;
    for (int i = 0; i < WL_BLOCK_COUNT; i++) {
        wl_block_t b = (wl_block_t)((i + 1) % WL_BLOCK_COUNT);   /* the blocks first, "Empty" last */
        int cx = (i % 3) * (tile_w + GAP), cy = (i / 3) * (TILE_H + GAP);
        bool fits = wl_fits(layout, wp.sel_row, wp.sel_col, b);
        bool is_cur = b == cur;
        lv_obj_t *t = box(wp.picker, cx, cy, tile_w, TILE_H);
        lv_obj_set_style_border_width(t, is_cur ? 2 : 1, 0);
        lv_obj_set_style_border_color(t, is_cur ? COL_COOL : COL_TEXT, 0);
        lv_obj_set_style_border_opa(t, is_cur ? LV_OPA_COVER : LINE_OPA, 0);
        lv_obj_set_style_radius(t, 10, 0);
        if (is_cur) {
            lv_obj_set_style_bg_color(t, COL_COOL, 0);
            lv_obj_set_style_bg_opa(t, LV_OPA_10, 0);
        }
        if (!fits) {
            lv_obj_set_style_opa(t, LV_OPA_30, 0);
        } else {
            lv_obj_set_clickable(t, true);
            lv_obj_add_event_cb(t, pick_event, LV_EVENT_CLICKED, (void *)(uintptr_t)b);
        }
        lv_obj_t *prev = b == WL_NONE ? text(t, FONT_LABEL, COL_FAINT, "--") : block_view(t, b, w);
        lv_obj_set_pos(prev, 14, 12);
        lv_obj_t *name = text(t, FONT_LABEL, is_cur ? COL_COOL : COL_DIM, wl_name(b));
        lv_obj_set_pos(name, 14, TILE_H - 20 - 12 - 4);
        for (int k = 0; k < 4; k++) {   /* the width as a row of four small cells */
            lv_obj_t *c = box(t, tile_w - 14 - 4 * 10 - 3 * 3 + k * 13, TILE_H - 12 - 10 - 6, 10, 10);
            bool on = k < wl_width(b);
            lv_obj_set_style_border_width(c, 1, 0);
            lv_obj_set_style_radius(c, 2, 0);
            lv_obj_set_style_border_color(c, on ? (is_cur ? COL_COOL : COL_TEXT) : COL_DIM, 0);
            lv_obj_set_style_border_opa(c, on ? LV_OPA_COVER : LV_OPA_40, 0);
            if (on) {
                lv_obj_set_style_bg_color(c, is_cur ? COL_COOL : COL_TEXT, 0);
                lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
            }
        }
    }
}

/* ---- touch on the zone: long press enters edit mode, a tap in edit mode selects a slot ---- */

static void zone_event(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_LONG_PRESSED && !wp.edit) {
        weather_page_edit(true, 0, 0);
    } else if (code == LV_EVENT_CLICKED && wp.edit) {
        lv_point_t p;
        lv_indev_get_point(lv_indev_active(), &p);
        lv_area_t a;
        lv_obj_get_coords(wp.hit, &a);
        int col = (p.x - a.x1) * WL_COLS / LEFT_W, row = (p.y - a.y1) / CELL_H;
        if (col >= 0 && col < WL_COLS && row >= 0 && row < WL_ROWS) {
            wp.sel_row = row;
            wp.sel_col = col;
        }
    }
}

static void done_event(lv_event_t *e)
{
    (void)e;
    weather_page_edit(false, 0, 0);
}

static void cancel_event(lv_event_t *e)
{
    (void)e;
    wl_layout_t before = wl_decode(wp.snapshot);
    wl_save(wp.settings, &before, lv_tick_get());
    weather_page_edit(false, 0, 0);
}

void weather_page_edit(bool on, int row, int col)
{
    if (on && !wp.edit) {
        for (int r = 0; r < WL_ROWS; r++) {
            wl_layout_t now = wl_load(wp.settings);
            wp.snapshot[r] = wl_encode_row(&now, r);
        }
    }
    wp.edit = on;
    wp.sel_row = row;
    wp.sel_col = col;
    wp.have_last = false;   /* redraw on the next refresh */
}

/* ---- hours and days ---- */

constexpr int HOURS_SHOWN = 6;   /* the record holds far more (WEATHER_HOURS) */

static void build_hours(const weather_rec_t *w, bool ghost)
{
    lv_obj_clean(wp.hours);
    int col_w = RIGHT_W / HOURS_SHOWN;
    for (int i = 0; i < HOURS_SHOWN; i++) {
        const weather_hour_t *h = &w->hours[i];
        lv_obj_t *c = box(wp.hours, i * col_w, 0, col_w, HOURS_H);
        lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_row(c, 7, 0);
        char s[16];
        hour_text(s, sizeof s, h->minute, wp.h12);
        text(c, FONT_LABEL, COL_DIM, s);
        lv_obj_t *g = glyph_small_create(c, GLYPH_HOUR_PX);
        glyph_small_set(g, GLYPH_HOUR_PX, ghost ? WEATHER_GLYPH_OVERCAST : weather_glyph(h->code, h->is_day));
        if (ghost) {
            lv_obj_set_style_opa(g, LV_OPA_20, 0);
        }
        degrees_text(s, sizeof s, h->temp);
        lv_obj_t *t = text(c, FONT_VALUE, COL_TEXT, s);
        lv_obj_set_height(t, 36);
        if (h->rain.valid) {
            snprintf(s, sizeof s, "%d%%", h->rain.v);
        } else {
            snprintf(s, sizeof s, "--");
        }
        lv_obj_t *r = text(c, FONT_LABEL, COL_COOL, s);
        lv_obj_set_height(r, 24);
    }
}

static void build_days(const weather_rec_t *w, bool ghost)
{
    static const char *const NAMES[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    lv_obj_clean(wp.days);
    int row_h = (PICKER_H - HOURS_H - 14 - 1) / WEATHER_DAYS;
    int lo_min = 10000, hi_max = -10000;
    for (int i = 0; i < WEATHER_DAYS; i++) {
        if (w->days[i].low.valid && w->days[i].high.valid) {
            lo_min = w->days[i].low.v < lo_min ? w->days[i].low.v : lo_min;
            hi_max = w->days[i].high.v > hi_max ? w->days[i].high.v : hi_max;
        }
    }
    int span = hi_max > lo_min ? hi_max - lo_min : 1;
    constexpr int TRACK_X = 258;
    constexpr int HI_W = 56;
    int track_w = RIGHT_W - HI_W - TRACK_X;
    for (int i = 0; i < WEATHER_DAYS; i++) {
        const weather_day_t *d = &w->days[i];
        lv_obj_t *r = box(wp.days, 0, i * row_h, RIGHT_W, row_h);
        if (i < WEATHER_DAYS - 1) {
            lv_obj_set_style_border_width(r, 1, 0);
            lv_obj_set_style_border_side(r, LV_BORDER_SIDE_BOTTOM, 0);
            lv_obj_set_style_border_color(r, COL_TEXT, 0);
            lv_obj_set_style_border_opa(r, LINE_OPA, 0);
        }
        char s[16];
        lv_obj_t *n = text(r, FONT_TEXT, COL_TEXT, d->weekday.valid ? NAMES[d->weekday.v] : "--");
        lv_obj_align(n, LV_ALIGN_LEFT_MID, 0, 0);
        lv_obj_t *g = glyph_small_create(r, GLYPH_DAY_PX);
        glyph_small_set(g, GLYPH_DAY_PX, ghost ? WEATHER_GLYPH_OVERCAST : weather_glyph(d->code, (opt_i16_t){.valid = true, .v = 1}));
        if (ghost) {
            lv_obj_set_style_opa(g, LV_OPA_20, 0);
        }
        lv_obj_align(g, LV_ALIGN_LEFT_MID, 84 + 6, 0);
        if (d->rain.valid) {
            snprintf(s, sizeof s, "%d%%", d->rain.v);
        } else {
            snprintf(s, sizeof s, "--");
        }
        lv_obj_t *rn = text(r, FONT_LABEL, COL_COOL, s);
        lv_obj_align(rn, LV_ALIGN_LEFT_MID, 132 + 6, 0);
        degrees_text(s, sizeof s, d->low);
        lv_obj_t *lo = text(r, FONT_TEXT, COL_DIM, s);
        lv_obj_set_width(lo, 56);
        lv_obj_set_style_text_align(lo, LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_set_style_pad_right(lo, 14, 0);
        lv_obj_align(lo, LV_ALIGN_LEFT_MID, 202, 0);
        lv_obj_t *track = box(r, TRACK_X, row_h / 2 - 4, track_w, 8);
        lv_obj_set_style_bg_color(track, COL_TEXT, 0);
        lv_obj_set_style_bg_opa(track, TRACK_OPA, 0);
        lv_obj_set_style_radius(track, 4, 0);
        if (d->low.valid && d->high.valid && !ghost) {   /* a missing value drops the bar, not the row */
            int x0 = (d->low.v - lo_min) * track_w / span;
            int x1 = (d->high.v - lo_min) * track_w / span;
            lv_obj_t *bar = box(track, x0, 0, x1 > x0 + 8 ? x1 - x0 : 8, 8);
            lv_obj_set_style_radius(bar, 4, 0);
            lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
            lv_obj_set_style_bg_color(bar, COL_COOL, 0);
            lv_obj_set_style_bg_grad_color(bar, COL_WARN, 0);
            lv_obj_set_style_bg_grad_dir(bar, LV_GRAD_DIR_HOR, 0);
        }
        degrees_text(s, sizeof s, d->high);
        lv_obj_t *hi = text(r, FONT_TEXT, COL_TEXT, s);
        lv_obj_set_width(hi, HI_W);
        lv_obj_set_style_pad_left(hi, 14, 0);
        lv_obj_align(hi, LV_ALIGN_LEFT_MID, RIGHT_W - HI_W, 0);
    }
}

/* ---- hero ---- */

/* Puts a number label so the digits' vertical centre is at `cy` (the label box is taller than the digits). */
static void place_digits(lv_obj_t *label, const lv_font_t *font, int x, int cy)
{
    int ascent = font->line_height - font->base_line;
    lv_obj_set_pos(label, x, cy + font->cap_height / 2 - ascent);
}

static void build_hero(const weather_rec_t *w, state_t state)
{
    char s[24];
    bool empty = state == OFFLINE_EMPTY;
    degrees_text(s, sizeof s, w->temp);
    if (w->temp.valid) {   /* the unit sits beside the number */
        snprintf(s, sizeof s, "%d", weather_degrees(w->temp.v, wp.fahrenheit));
    }
    lv_label_set_text(wp.temp, s);
    lv_obj_set_style_text_color(wp.temp, empty ? COL_FAINT : COL_TEXT, 0);
    place_digits(wp.temp, FONT_HERO, 0, HERO_H / 2);
    lv_obj_update_layout(wp.temp);
    int ux = lv_obj_get_width(wp.temp) + (w->temp.valid ? 0 : 10);

    lv_label_set_text(wp.unit, wp.fahrenheit ? "\xC2\xB0""F" : "\xC2\xB0""C");
    lv_obj_set_pos(wp.unit, ux, 16 + 8);
    lv_obj_set_pos(wp.feels_row, ux, 16 + 8 + 24 + 6);
    degrees_text(s, sizeof s, w->feels);
    lv_label_set_text(wp.feels_text, s);

    weather_glyph_t g = empty ? WEATHER_GLYPH_OVERCAST : weather_glyph(w->code, w->is_day);
    glyph_set(wp.glyph, g, state == LIVE);
    lv_obj_set_style_opa(wp.glyph, empty ? LV_OPA_20 : LV_OPA_COVER, 0);
    lv_label_set_text(wp.cond, empty ? "No data" : weather_condition(w->code, w->is_day));
    lv_obj_set_style_text_color(wp.cond, empty ? COL_DIM : COL_TEXT, 0);
}

/* ---- render ---- */

static void tint(const weather_rec_t *w)
{
    weather_glyph_t g = weather_glyph(w->code, w->is_day);
    lv_color_t stops[3];
    if (w->is_day.valid && w->is_day.v == 0) {   /* night */
        stops[0] = lv_color_hex(0x0D1020);
        stops[1] = lv_color_hex(0x151934);
        stops[2] = lv_color_hex(0x1E1B3D);
    } else if (g == WEATHER_GLYPH_RAIN || g == WEATHER_GLYPH_DRIZZLE || g == WEATHER_GLYPH_STORM ||
               g == WEATHER_GLYPH_SNOW || g == WEATHER_GLYPH_SLEET) {
        stops[0] = lv_color_hex(0x141B2B);
        stops[1] = lv_color_hex(0x1C2A3D);
        stops[2] = lv_color_hex(0x26384A);
    } else {
        stops[0] = lv_color_hex(0x14303F);
        stops[1] = lv_color_hex(0x1D4558);
        stops[2] = lv_color_hex(0x2B5A66);
    }
    /* The mockup's linear-gradient(160deg, a 0%, b 55%, c 100%) on the LAYOUT_SCREEN_W x 452 screen, drawn straight
     * down: a diagonal needs LVGL's complex gradients, which cost CPU on every redraw of the screen. */
    static lv_grad_dsc_t grad;
    static const lv_opa_t opas[3] = {LV_OPA_COVER, LV_OPA_COVER, LV_OPA_COVER};
    static const uint8_t fracs[3] = {0, 140, 255};
    lv_grad_init_stops(&grad, stops, opas, fracs, 3);
    lv_grad_vertical_init(&grad);
    lv_obj_set_style_bg_grad(wp.tile, &grad, 0);
    lv_obj_set_style_bg_opa(wp.tile, LV_OPA_COVER, 0);
}

static void age_text(char *buf, size_t n, uint32_t age_ms)
{
    uint32_t min = age_ms / 60'000;
    if (min < 60) {
        snprintf(buf, n, "%u min", (unsigned)(min ? min : 1));
    } else {
        snprintf(buf, n, "%u h", (unsigned)(min / 60));
    }
}

static void render(state_t state, const weather_rec_t *w, const store_info_t *info)
{
    wp.state = state;
    wp.rec = *w;
    wp.fahrenheit = weather_use_fahrenheit(wp.settings);
    wp.mph = weather_use_mph(wp.settings);
    wp.h12 = wp.settings->v.time_fmt == TIME_FMT_12H;
    bool loading = state == LOADING;
    bool stale = state == STALE;
    wl_layout_t layout = wl_load(wp.settings);

    tint(w);
    lv_label_set_text(wp.city, w->city[0] != '\0' ? w->city : PLACE_DEFAULT.name);

    /* city row: the age keeps its place, the name gives way */
    lv_obj_set_hidden(wp.age_row, !stale || wp.edit);
    if (stale) {
        char s[16];
        age_text(s, sizeof s, info->age_ms);
        lv_label_set_text(wp.age_text, s);
    }
    lv_obj_set_width(wp.city, LEFT_W - 32 - (stale && !wp.edit ? 120 : (wp.edit ? 280 : 0)));
    bool edit_changed = wp.edit != wp.shown_edit;
    set_opa(wp.city, wp.edit ? LV_OPA_40 : LV_OPA_COVER, edit_changed);
    set_opa(wp.pin, wp.edit ? LV_OPA_40 : LV_OPA_COVER, edit_changed);
    lv_obj_set_hidden(wp.done, !wp.edit);
    lv_obj_set_hidden(wp.cancel, !wp.edit);

    lv_obj_set_hidden(wp.skeleton, !loading);
    lv_obj_set_hidden(wp.hero, loading);
    lv_obj_set_hidden(wp.zone, loading);
    lv_obj_set_hidden(wp.right, loading || wp.edit);
    lv_obj_set_hidden(wp.picker, loading || !wp.edit);
    lv_obj_set_hidden(wp.loading_text, !loading);
    if (loading) {
        return;
    }

    build_hero(w, state);
    set_opa(wp.hero, wp.edit ? LV_OPA_30 : stale ? LV_OPA_50 : LV_OPA_COVER, edit_changed);
    lv_opa_t zone_opa = stale && !wp.edit ? LV_OPA_50 : LV_OPA_COVER;
    if (edit_changed) {   /* the blocks re-pack between the live and the edit view */
        fade(wp.zone, LV_OPA_20, zone_opa);
    } else {
        set_opa(wp.zone, zone_opa, false);
    }
    lv_opa_t right_opa = stale ? LV_OPA_50 : LV_OPA_COVER;
    if (edit_changed && !wp.edit) {
        fade(wp.right, LV_OPA_TRANSP, right_opa);
    } else {
        set_opa(wp.right, right_opa, false);
    }
    if (edit_changed && wp.edit) {
        fade(wp.picker, LV_OPA_TRANSP, LV_OPA_COVER);
        fade(wp.done, LV_OPA_TRANSP, LV_OPA_COVER);
        fade(wp.cancel, LV_OPA_TRANSP, LV_OPA_COVER);
    }

    if (state == OFFLINE_EMPTY) {   /* the reason instead of the blocks */
        lv_obj_clean(wp.zone);
        wp.hit = nullptr;
        lv_obj_t *row = row_box(wp.zone, 10);
        lv_obj_set_pos(row, 0, 0);
        icon(row, ICON_WIFI, 24, COL_HOT);
        text(row, FONT_LABEL, COL_HOT, "No connection");
        lv_obj_t *retry = text(wp.zone, FONT_LABEL, COL_DIM, "Retrying");
        lv_obj_set_pos(retry, 34, 34);
    } else {
        build_zone(&layout, w);
    }
    build_hours(w, state == OFFLINE_EMPTY);
    build_days(w, state == OFFLINE_EMPTY);
    if (wp.edit) {
        build_picker(&layout, w);
    }
    /* a moved selection fades in rather than jumping */
    if (wp.edit && !edit_changed && wp.sel_frame != nullptr &&
        (wp.sel_row != wp.shown_row || wp.sel_col != wp.shown_col)) {
        fade(wp.sel_frame, LV_OPA_30, LV_OPA_COVER);
    }
    wp.shown_edit = wp.edit;
    wp.shown_row = wp.sel_row;
    wp.shown_col = wp.sel_col;
}

void weather_page_refresh(const store_t *store, uint32_t now_ms)
{
    if (wp.tile == nullptr) {
        return;
    }
    weather_rec_t rec = {};
    store_info_t info = {};
    bool have = store_read(store, STORE_WEATHER, &rec, sizeof rec, now_ms, &info);
    state_t state;
    if (!have) {
        state = now_ms < LOADING_MS ? LOADING : OFFLINE_EMPTY;
    } else {
        state = info.freshness == REC_FRESH && info.src == SRC_LIVE ? LIVE : STALE;
    }

    signature_t sig = {};
    sig.version = have ? info.version : 0;
    sig.state = state;
    sig.age_min = state == STALE ? info.age_ms / 60'000 : 0;
    sig.units = (uint8_t)(weather_use_fahrenheit(wp.settings) | weather_use_mph(wp.settings) << 1 |
                          (wp.settings->v.time_fmt == TIME_FMT_12H) << 2);
    sig.rows[0] = wp.settings->v.wx_row0;
    sig.rows[1] = wp.settings->v.wx_row1;
    sig.rows[2] = wp.settings->v.wx_row2;
    sig.edit = wp.edit;
    sig.sel_row = (int8_t)wp.sel_row;
    sig.sel_col = (int8_t)wp.sel_col;
    if (wp.have_last && memcmp(&sig, &wp.last, sizeof sig) == 0) {
        return;
    }
    wp.last = sig;
    wp.have_last = true;
    render(state, &rec, &info);
}

bool weather_page_attention(void)
{
    return wp.state == STALE || wp.state == OFFLINE_EMPTY;
}

/* ---- build ---- */

static void build_skeleton(void)
{
    wp.skeleton = box(wp.root, 0, 0, LAYOUT_SCREEN_W, LAYOUT_AREA_H);
    skeleton_shape(wp.skeleton, LAYOUT_MARGIN, HERO_Y + 34, 150, 100, false);
    skeleton_shape(wp.skeleton, LAYOUT_MARGIN + 190, HERO_Y + 34, 36, 26, false);
    skeleton_shape(wp.skeleton, LAYOUT_MARGIN + 190, HERO_Y + 70, 56, 26, false);
    skeleton_shape(wp.skeleton, LAYOUT_MARGIN + LEFT_W - GLYPH_COL_W + 20, HERO_Y + 8, 112, 112, true);
    skeleton_shape(wp.skeleton, LAYOUT_MARGIN + LEFT_W - GLYPH_COL_W + 20, HERO_Y + 128, 110, 24, false);
    int col_w = RIGHT_W / HOURS_SHOWN;
    for (int i = 0; i < HOURS_SHOWN; i++) {
        int cx = RIGHT_X + i * col_w + col_w / 2;
        skeleton_shape(wp.skeleton, cx - 28, TOP_Y, 56, 20, false);
        skeleton_shape(wp.skeleton, cx - 22, TOP_Y + 31, 44, 44, true);
        skeleton_shape(wp.skeleton, cx - 27, TOP_Y + 84, 54, 28, false);
    }
    for (int i = 0; i < WEATHER_DAYS; i++) {
        int step = (PICKER_H - HOURS_H - 15) / WEATHER_DAYS;
        int y = TOP_Y + HOURS_H + 15 + i * step + (step - 22) / 2;
        skeleton_shape(wp.skeleton, RIGHT_X, y, 60, 22, false);
        skeleton_shape(wp.skeleton, RIGHT_X + 104, y + 6, RIGHT_W - 104, 10, false);
    }
    wp.loading_text = text(wp.root, FONT_LABEL, COL_DIM, "Loading weather...");
    lv_obj_set_pos(wp.loading_text, LAYOUT_MARGIN, ZONE_Y + 60);
}

void weather_page_build(lv_obj_t *tile, settings_t *settings)
{
    memset(&wp, 0, sizeof wp);
    wp.settings = settings;
    wp.tile = tile;
    wp.root = box(tile, 0, LAYOUT_BAR_H, LAYOUT_SCREEN_W, LAYOUT_AREA_H);
    lv_obj_set_scrollable(tile, false);
    lv_obj_set_style_pad_all(tile, 0, 0);

    /* city row and its stale age / Done button */
    wp.pin = icon(wp.root, ICON_PIN, 24, COL_DIM);
    lv_obj_set_pos(wp.pin, LAYOUT_MARGIN, TOP_Y + 3);
    wp.city = text(wp.root, FONT_TEXT, COL_DIM, "");
    lv_label_set_long_mode(wp.city, LV_LABEL_LONG_DOT);
    lv_obj_set_pos(wp.city, LAYOUT_MARGIN + 32, TOP_Y);
    wp.age_row = row_box(wp.root, 6);
    lv_obj_set_pos(wp.age_row, LAYOUT_MARGIN + LEFT_W - 90, TOP_Y);
    icon(wp.age_row, ICON_CLOCK, 24, COL_WARN);
    wp.age_text = text(wp.age_row, FONT_LABEL, COL_WARN, "");
    wp.cancel = row_box(wp.root, 8);
    lv_obj_set_pos(wp.cancel, LAYOUT_MARGIN + LEFT_W - 96 - 28 - 132, TOP_Y - 4);
    lv_obj_set_height(wp.cancel, 40);
    lv_obj_set_clickable(wp.cancel, true);
    lv_obj_add_event_cb(wp.cancel, cancel_event, LV_EVENT_CLICKED, nullptr);
    icon(wp.cancel, ICON_CLOSE, 24, COL_DIM);
    text(wp.cancel, FONT_TEXT, COL_DIM, "Cancel");
    wp.done = row_box(wp.root, 8);
    lv_obj_set_pos(wp.done, LAYOUT_MARGIN + LEFT_W - 96, TOP_Y - 4);
    lv_obj_set_height(wp.done, 40);
    lv_obj_set_clickable(wp.done, true);
    lv_obj_add_event_cb(wp.done, done_event, LV_EVENT_CLICKED, nullptr);
    icon(wp.done, ICON_CHECK, 24, COL_OK);
    text(wp.done, FONT_TEXT, COL_OK, "Done");

    /* hero */
    wp.hero = box(wp.root, LAYOUT_MARGIN, HERO_Y, LEFT_W, HERO_H);
    wp.temp = text(wp.hero, FONT_HERO, COL_TEXT, "");
    wp.unit = text(wp.hero, FONT_TEXT, COL_DIM, "");
    wp.feels_row = row_box(wp.hero, 6);
    icon(wp.feels_row, ICON_TEMP, 24, COL_DIM);
    wp.feels_text = text(wp.feels_row, FONT_TEXT, COL_DIM, "");
    wp.glyph = glyph_create(wp.hero);
    lv_obj_set_pos(wp.glyph, LEFT_W - GLYPH_COL_W + (GLYPH_COL_W - GLYPH_LARGE_PX) / 2, 8);
    wp.cond = text(wp.hero, FONT_TEXT, COL_TEXT, "");
    lv_obj_set_width(wp.cond, GLYPH_COL_W);
    lv_label_set_long_mode(wp.cond, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(wp.cond, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(wp.cond, LEFT_W - GLYPH_COL_W, 8 + GLYPH_LARGE_PX + 6);

    /* editable zone */
    wp.zone = box(wp.root, LAYOUT_MARGIN, ZONE_Y, LEFT_W, WL_ROWS * CELL_H);

    /* right side: hours, a rule, four days; or the picker in edit mode */
    wp.right = box(wp.root, RIGHT_X, TOP_Y, RIGHT_W, PICKER_H);
    wp.hours = box(wp.right, 0, 0, RIGHT_W, HOURS_H);
    wp.rule = box(wp.right, 0, HOURS_H + 14, RIGHT_W, 1);
    lv_obj_set_style_bg_color(wp.rule, COL_TEXT, 0);
    lv_obj_set_style_bg_opa(wp.rule, LINE_OPA, 0);
    wp.days = box(wp.right, 0, HOURS_H + 15, RIGHT_W, PICKER_H - HOURS_H - 15);
    wp.picker = box(wp.root, RIGHT_X, TOP_Y, RIGHT_W, PICKER_H);

    /* the thin divider between the two columns */
    lv_obj_t *divider = box(wp.root, LAYOUT_MARGIN + 443, TOP_Y, 1, PICKER_H);
    lv_obj_set_style_bg_color(divider, COL_TEXT, 0);
    lv_obj_set_style_bg_opa(divider, LINE_OPA, 0);

    build_skeleton();
    wp.state = LOADING;
    lv_obj_set_hidden(wp.age_row, true);
    lv_obj_set_hidden(wp.done, true);
    lv_obj_set_hidden(wp.cancel, true);
    lv_obj_set_hidden(wp.picker, true);
}
