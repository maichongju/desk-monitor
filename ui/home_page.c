#include "home_page.h"

#include <stdio.h>
#include <string.h>

#include "clockfmt.h"
#include "glyph.h"
#include "home.h"
#include "place/place.h"
#include "records.h"
#include "theme.h"
#include "layout.h"
#include "weather/weather.h"

/* Geometry inside the tile (LAYOUT_SCREEN_W x 452). The root is the LAYOUT_SCREEN_W x 412 area under the top bar; the mockup puts a
 * 36 px margin on the sides, 6 px above and 20 px below, and a 500 px weather column on the right. */
constexpr int PAD_TOP = 6;
constexpr int BOTTOM = LAYOUT_AREA_H - LAYOUT_EDGE;      /* stocks and hours end on this edge */
constexpr int RIGHT_W = 500;
constexpr int RIGHT_X = LAYOUT_SCREEN_W - LAYOUT_MARGIN - RIGHT_W;
constexpr int CLOCK_LINE = 185;           /* the clock's line box: 0.9 of its 206 px */
constexpr int CLOCK_SPACE = -9;           /* -0.045 em, as the mockup tightens the digits */
constexpr int DATE_GAP = 14;              /* clock to date */
constexpr int PC_GAP = 22;                /* date to PC line */
constexpr int HOURS_SHOWN = 5;
constexpr int STOCKS_SHOWN = 3;
constexpr int LOADING_MS = 20'000;        /* nothing received for this long since start: say it is unavailable */
constexpr lv_opa_t DARK_OPA = 204;        /* after dark text and glyphs dim by about 20 percent */
constexpr lv_opa_t STALE_OPA = LV_OPA_50;
constexpr uint32_t STALE_MARK_MS = 30 * 60'000;   /* cached weather older than this gets its age beside the city */
constexpr lv_opa_t SHIMMER_LOW = LV_OPA_40;       /* the loading blocks pulse between full and this */
constexpr uint32_t SHIMMER_MS = 900;
constexpr lv_opa_t BLOCK_OPA = 31;                /* the mockup's white at 12 percent, as on the Weather page */

typedef enum : uint8_t { W_LOADING, W_UNAVAILABLE, W_LIVE, W_STALE } wstate_t;

static struct {
    settings_t *settings;
    lv_obj_t   *tile, *root;
    lv_obj_t   *clock, *pc, *stocks, *right, *age;   /* full-size layers, each rebuilt on its own */

    /* what each layer showed last, so a layer is rebuilt only when its data changed */
    uint8_t   clock_sig[16], pc_sig[32], right_sig[24];
    uint16_t  stocks_version;
    uint8_t   stocks_flags;
    uint8_t   tint_sig[4];
    bool      have_clock, have_pc, have_right, have_stocks, have_tint;
    stocks_rec_t stocks_rec;
} hp;

/* ---- small helpers ---- */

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

static lv_obj_t *col_box(lv_obj_t *parent, int gap, lv_flex_align_t cross)
{
    lv_obj_t *o = box(parent, 0, 0, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(o, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(o, LV_FLEX_ALIGN_START, cross, cross);
    lv_obj_set_style_pad_row(o, gap, 0);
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

/* A label whose digits sit centred on `cy` (the label box is taller than the digits). */
static void place_digits(lv_obj_t *label, const lv_font_t *font, int x, int cy)
{
    int ascent = font->line_height - font->base_line;
    lv_obj_set_pos(label, x, cy + font->cap_height / 2 - ascent);
}

static void layer_clear(lv_obj_t *layer)
{
    lv_obj_clean(layer);
}

/* A layer's last signature is kept as bytes; true when `sig` differs and is stored. */
static bool changed(void *last, bool *have, const void *sig, size_t n)
{
    if (*have && memcmp(last, sig, n) == 0) {
        return false;
    }
    memcpy(last, sig, n);
    *have = true;
    return true;
}

/* "14:07" or "2:07" and "PM". */
static void clock_text(char *buf, size_t n, char *suffix, size_t suffix_n, int hour, int minute, bool h12)
{
    clockfmt_time(buf, n, suffix, suffix_n, hour, minute, !h12);
}

/* Minutes after midnight as "17:12" or "5:12 PM"; "--" when missing. */
static void minutes_text(char *buf, size_t n, opt_i16_t minute, bool h12)
{
    if (!minute.valid) {
        snprintf(buf, n, "--");
        return;
    }
    char t[16], suffix[4];
    clockfmt_time(t, sizeof t, suffix, sizeof suffix, minute.v / 60, minute.v % 60, !h12);
    snprintf(buf, n, suffix[0] != '\0' ? "%s %s" : "%s", t, suffix);
}

/* An hour of the forecast: "15" or "3 PM". */
static void hour_text(char *buf, size_t n, opt_i16_t minute, bool h12)
{
    if (!minute.valid) {
        snprintf(buf, n, "--");
    } else if (h12) {
        int h = minute.v / 60;
        snprintf(buf, n, "%d %s", h % 12 == 0 ? 12 : h % 12, h < 12 ? "AM" : "PM");
    } else {
        snprintf(buf, n, "%d", minute.v / 60);
    }
}

static void degrees_text(char *buf, size_t n, opt_i16_t tenths, bool fahrenheit)
{
    if (tenths.valid) {
        snprintf(buf, n, "%d\xC2\xB0", weather_degrees(tenths.v, fahrenheit));
    } else {
        snprintf(buf, n, "--");
    }
}

/* ---- the clock and the date ---- */

/* Top of the clock's line box. The Detail layout starts at the top; Simple centres clock and date as one group
 * (and the weather beside it as another). */
static int clock_top(bool simple)
{
    if (!simple) {
        return PAD_TOP;
    }
    int group = CLOCK_LINE + DATE_GAP + lv_font_get_line_height(FONT_DATE);
    return PAD_TOP + (BOTTOM - PAD_TOP - group) / 2;
}

static void build_clock(const time_rec_t *t, bool have, bool simple, bool h12)
{
    layer_clear(hp.clock);
    char buf[16], suffix[4];
    clock_text(buf, sizeof buf, suffix, sizeof suffix, have ? t->hour : -1, have ? t->minute : -1, h12);
    int top = clock_top(simple);

    lv_obj_t *c = text(hp.clock, FONT_CLOCK, COL_TEXT, buf);
    lv_obj_set_style_text_letter_space(c, CLOCK_SPACE, 0);
    int lh = lv_font_get_line_height(FONT_CLOCK);
    int x = LAYOUT_MARGIN - 8;
    int y = top + (CLOCK_LINE - lh) / 2;
    lv_obj_set_pos(c, x, y);
    if (suffix[0] != '\0') {   /* AM or PM beside the digits, level with their top */
        lv_obj_update_layout(c);
        int baseline = y + lh - FONT_CLOCK->base_line;
        lv_obj_t *ap = text(hp.clock, FONT_DATE, COL_DIM, suffix);
        lv_obj_set_pos(ap, x + lv_obj_get_width(c) + 12, baseline - FONT_CLOCK->cap_height + 4);
    }

    if (have && t->day > 0) {
        lv_obj_t *row = row_box(hp.clock, DATE_GAP);
        lv_obj_set_pos(row, LAYOUT_MARGIN, top + CLOCK_LINE + DATE_GAP);
        text(row, FONT_DATE, COL_TEXT, clockfmt_weekday(t->weekday));
        char d[32];
        snprintf(d, sizeof d, "%d %s", t->day, clockfmt_month(t->month));
        text(row, FONT_DATE, COL_DIM, d);
    }
}

/* ---- the PC line ---- */

static void build_pc(const home_pc_t *pc, const sys_rec_t *sys, bool fahrenheit)
{
    layer_clear(hp.pc);
    if (!home_pc_any(pc)) {   /* the item is dropped, never shown as offline */
        return;
    }
    lv_obj_t *row = row_box(hp.pc, 22);
    lv_obj_set_pos(row, LAYOUT_MARGIN, PAD_TOP + CLOCK_LINE + DATE_GAP + lv_font_get_line_height(FONT_DATE) + PC_GAP);
    char s[24];
    if (pc->cpu) {
        lv_obj_t *item = row_box(row, 8);
        icon(item, ICON_CPU, 24, COL_DIM);
        snprintf(s, sizeof s, "%d%%", pc->cpu_pct);
        text(item, FONT_TEXT, COL_TEXT, s);
    }
    if (pc->gpu) {
        lv_obj_t *item = row_box(row, 8);
        icon(item, ICON_GPU, 24, COL_DIM);
        snprintf(s, sizeof s, "%d\xC2\xB0", weather_degrees((int16_t)(pc->gpu_temp * 10), fahrenheit));
        text(item, FONT_TEXT, COL_TEXT, s);
    }
    if (pc->net) {
        lv_obj_t *item = row_box(row, 8);
        icon(item, ICON_DOWN, 24, COL_DIM);
        home_fmt_rate(s, sizeof s, sys->net_rx.v);
        text(item, FONT_TEXT, COL_TEXT, s);
        lv_obj_t *up = icon(item, ICON_UPL, 24, COL_DIM);
        lv_obj_set_style_margin_left(up, 8, 0);
        home_fmt_rate(s, sizeof s, sys->net_tx.v);
        text(item, FONT_TEXT, COL_TEXT, s);
    }
}

/* ---- the top stocks ---- */

static void build_stocks(const stocks_rec_t *rec)
{
    layer_clear(hp.stocks);
    lv_obj_t *row = row_box(hp.stocks, 34);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    int shown = 0;
    for (int i = 0; i < rec->count && i < STOCKS_MAX && shown < STOCKS_SHOWN; i++) {
        const stock_t *s = &rec->s[i];
        shown++;
        lv_obj_t *col = col_box(row, 0, LV_FLEX_ALIGN_START);
        text(col, FONT_LABEL, COL_DIM, s->symbol);
        lv_obj_t *line = row_box(col, 10);
        char b[24];
        if (!s->have || !s->price.valid) {   /* no price yet: the symbol and a dash, no spinner */
            text(line, FONT_TEXT, COL_DIM, "--");
            continue;
        }
        stocks_fmt_price(b, sizeof b, s->price.v);
        text(line, FONT_TEXT, COL_TEXT, b);
        if (s->pct.valid) {
            lv_color_t c = s->pct.v < 0 ? COL_HOT : COL_OK;
            icon(line, s->pct.v < 0 ? ICON_ADN : ICON_AUP, 20, c);
            stocks_fmt_pct_abs(b, sizeof b, s->pct.v);
            text(line, FONT_TEXT, c, b);
        }
    }
    if (shown == 0) {
        return;
    }
    lv_obj_update_layout(row);
    lv_obj_set_pos(row, LAYOUT_MARGIN, BOTTOM - lv_obj_get_height(row));
}

/* ---- the weather ---- */

static lv_obj_t *block(lv_obj_t *parent, int x, int y, int w, int h, bool round)
{
    lv_obj_t *o = box(parent, x, y, w, h);
    lv_obj_set_style_bg_color(o, COL_TEXT, 0);
    lv_obj_set_style_bg_opa(o, BLOCK_OPA, 0);
    lv_obj_set_style_radius(o, round ? LV_RADIUS_CIRCLE : 8, 0);
    return o;
}

static void shimmer_cb(void *var, int32_t v)
{
    lv_obj_set_style_opa(var, (lv_opa_t)v, 0);
}

/* The weather layer pulses while its blocks stand in for data; any other state stops it. */
static void shimmer(bool on)
{
    lv_anim_delete(hp.right, shimmer_cb);
    lv_obj_set_style_opa(hp.right, LV_OPA_COVER, 0);
    if (!on) {
        return;
    }
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, hp.right);
    lv_anim_set_exec_cb(&a, shimmer_cb);
    lv_anim_set_values(&a, LV_OPA_COVER, SHIMMER_LOW);
    lv_anim_set_duration(&a, SHIMMER_MS);
    lv_anim_set_reverse_duration(&a, SHIMMER_MS);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_start(&a);
}

/* Grey blocks where the weather will be, in the places the data takes (mockup "Loading states"). */
static void build_skeleton(bool simple)
{
    if (simple) {
        int g_h = GLYPH_LARGE_PX;
        int nrow_h = lv_font_get_line_height(FONT_TEXT);
        int y = PAD_TOP + (BOTTOM - PAD_TOP - (g_h + 14 + nrow_h)) / 2;
        block(hp.right, RIGHT_X, y, g_h, g_h, true);
        block(hp.right, RIGHT_X + g_h + 22, y + (g_h - 34) / 2, 110, 34, false);
        int iy = y + g_h + 14 + (nrow_h - 24) / 2;
        block(hp.right, RIGHT_X, iy, 70, 24, false);
        block(hp.right, RIGHT_X + 100, iy, 80, 24, false);
        return;
    }
    lv_obj_t *pin = icon(hp.right, ICON_PIN, 24, COL_DIM);
    lv_obj_set_pos(pin, RIGHT_X, PAD_TOP + 2);
    lv_obj_t *city = text(hp.right, FONT_TEXT, COL_DIM, PLACE_DEFAULT.name);
    lv_label_set_long_mode(city, LV_LABEL_LONG_DOT);
    lv_obj_set_width(city, RIGHT_W - 32);
    lv_obj_set_pos(city, RIGHT_X + 32, PAD_TOP);

    int row_y = PAD_TOP + lv_font_get_line_height(FONT_TEXT) + 6;
    constexpr int hero_h = 106;
    block(hp.right, RIGHT_X, row_y + 3, 168, 100, false);
    block(hp.right, RIGHT_X + RIGHT_W - 88 + 3, row_y + (hero_h - 88) / 2, 88, 88, true);
    int cy = row_y + hero_h + 8 + (lv_font_get_line_height(FONT_TEXT) - 24) / 2;
    block(hp.right, RIGHT_X, cy, 150, 24, false);
    block(hp.right, RIGHT_X + 172, cy, 110, 24, false);

    constexpr int col_w = 56;
    int hours_h = lv_font_get_line_height(FONT_LABEL) + 4 + GLYPH_HOUR_PX + 4 + lv_font_get_line_height(FONT_TEXT);
    int top = BOTTOM - hours_h;
    for (int i = 0; i < HOURS_SHOWN; i++) {
        int cx = RIGHT_X + col_w / 2 + i * (RIGHT_W - col_w) / (HOURS_SHOWN - 1);
        block(hp.right, cx - 12, top + (lv_font_get_line_height(FONT_LABEL) - 18) / 2, 24, 18, false);
        block(hp.right, cx - 20, top + lv_font_get_line_height(FONT_LABEL) + 4 + (GLYPH_HOUR_PX - 40) / 2, 40, 40, true);
        block(hp.right, cx - 20, BOTTOM - lv_font_get_line_height(FONT_TEXT) + (lv_font_get_line_height(FONT_TEXT) - 24) / 2, 40, 24, false);
    }
}

/* "2 h" or "45 min", as on the Weather page. */
static void age_text(char *buf, size_t n, uint32_t age_min)
{
    if (age_min < 60) {
        snprintf(buf, n, "%u min", (unsigned)(age_min ? age_min : 1));
    } else {
        snprintf(buf, n, "%u h", (unsigned)(age_min / 60));
    }
}

/* Cached weather older than half an hour: a warm clock and the age, full strength over the dimmed weather. */
static void build_age(uint32_t age_min, bool simple)
{
    char s[16];
    age_text(s, sizeof s, age_min);
    lv_obj_t *row = row_box(hp.age, 6);
    icon(row, ICON_CLOCK, 24, COL_WARN);
    text(row, FONT_TEXT, COL_WARN, s);
    lv_obj_update_layout(row);
    int y = PAD_TOP;
    if (simple) {   /* level with the middle of the glyph row */
        int group = GLYPH_LARGE_PX + 14 + lv_font_get_line_height(FONT_TEXT);
        y = PAD_TOP + (BOTTOM - PAD_TOP - group) / 2 + (GLYPH_LARGE_PX - lv_obj_get_height(row)) / 2;
    }
    lv_obj_set_pos(row, RIGHT_X + RIGHT_W - lv_obj_get_width(row), y);
}

static void build_unavailable(void)
{
    lv_obj_t *row = row_box(hp.right, 10);
    lv_obj_set_pos(row, RIGHT_X, PAD_TOP);
    icon(row, ICON_WIFI, 24, COL_HOT);
    text(row, FONT_TEXT, COL_HOT, "No weather");
}

static void build_hours(const weather_rec_t *w, bool fahrenheit, bool h12)
{
    bool any_rain = false;
    for (int i = 1; i <= HOURS_SHOWN; i++) {
        any_rain |= home_show_rain(w->hours[i].rain);
    }
    /* wide enough for "100%" beside its drop; the row is widened by the same amount so the centres stay where they were */
    constexpr int col_w = 76;
    constexpr int pad = (col_w - 56) / 2;
    lv_obj_t *hours = box(hp.right, RIGHT_X - pad, 0, RIGHT_W + 2 * pad, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(hours, LV_FLEX_FLOW_ROW);
    /* narrow columns spread edge to edge, so the first hour lines up with the city and the last with the glyph */
    lv_obj_set_flex_align(hours, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    for (int i = 0; i < HOURS_SHOWN; i++) {
        const weather_hour_t *h = &w->hours[i + 1];   /* hours[0] is the current hour */
        lv_obj_t *col = col_box(hours, 4, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_width(col, col_w);
        char s[16];
        hour_text(s, sizeof s, h->minute, h12);
        text(col, FONT_LABEL, COL_DIM, s);
        lv_obj_t *g = glyph_small_create(col, GLYPH_HOUR_PX);
        glyph_small_set(g, GLYPH_HOUR_PX, weather_glyph(h->code, h->is_day));
        degrees_text(s, sizeof s, h->temp, fahrenheit);
        text(col, FONT_TEXT, COL_TEXT, s);
        if (any_rain) {   /* every column keeps the row, so the temperatures stay level */
            lv_obj_t *r = row_box(col, 2);
            lv_obj_set_height(r, lv_font_get_line_height(FONT_LABEL));
            if (home_show_rain(h->rain)) {
                icon(r, ICON_DROP, 20, COL_COOL);
                snprintf(s, sizeof s, "%d%%", h->rain.v);
                text(r, FONT_LABEL, COL_COOL, s);
            }
        }
    }
    lv_obj_update_layout(hours);
    lv_obj_set_y(hours, BOTTOM - lv_obj_get_height(hours));
}

static void build_detail(const weather_rec_t *w, wstate_t state, bool fahrenheit, bool mph, bool h12, bool aged)
{
    lv_obj_t *pin = icon(hp.right, ICON_PIN, 24, COL_DIM);
    lv_obj_set_pos(pin, RIGHT_X, PAD_TOP + 2);
    lv_obj_t *city = text(hp.right, FONT_TEXT, COL_DIM, w->city[0] != '\0' ? w->city : "");
    lv_label_set_long_mode(city, LV_LABEL_LONG_DOT);
    lv_obj_set_width(city, RIGHT_W - 32 - (aged ? 130 : 0));   /* the age keeps its place, the name gives way */
    lv_obj_set_pos(city, RIGHT_X + 32, PAD_TOP);

    /* temperature, its unit and, when it differs enough, the feels-like beside it */
    int row_y = PAD_TOP + lv_font_get_line_height(FONT_TEXT) + 6;
    int hero_h = 106;   /* 0.95 of 112 px */
    int cy = row_y + hero_h / 2;
    char s[24];
    if (w->temp.valid) {
        snprintf(s, sizeof s, "%d", weather_degrees(w->temp.v, fahrenheit));
    } else {
        snprintf(s, sizeof s, "--");
    }
    lv_obj_t *temp = text(hp.right, FONT_HERO, COL_TEXT, s);
    place_digits(temp, FONT_HERO, RIGHT_X, cy);
    lv_obj_update_layout(temp);
    int ux = RIGHT_X + lv_obj_get_width(temp) + 6;
    int digit_top = cy - FONT_HERO->cap_height / 2;
    if (w->temp.valid) {
        lv_obj_t *unit = text(hp.right, FONT_TEXT, COL_DIM, fahrenheit ? "\xC2\xB0""F" : "\xC2\xB0""C");
        lv_obj_set_pos(unit, ux, digit_top);
        lv_obj_update_layout(unit);
        if (home_show_feels(w, fahrenheit)) {
            lv_obj_t *fl = row_box(hp.right, 6);
            icon(fl, ICON_TEMP, 24, COL_DIM);
            degrees_text(s, sizeof s, w->feels, fahrenheit);
            text(fl, FONT_TEXT, COL_DIM, s);
            lv_obj_set_pos(fl, ux + lv_obj_get_width(unit) + 12, digit_top + 40);
        }
    }

    lv_obj_t *g = glyph_create(hp.right);
    lv_obj_set_pos(g, RIGHT_X + RIGHT_W - GLYPH_LARGE_PX + 6, row_y + (hero_h - GLYPH_LARGE_PX) / 2);
    glyph_set(g, weather_glyph(w->code, w->is_day), state == W_LIVE);

    /* condition, high and low, and the wind chip when it blows hard */
    lv_obj_t *line = row_box(hp.right, 22);
    lv_obj_set_pos(line, RIGHT_X, row_y + hero_h + 8);
    text(line, FONT_TEXT, COL_TEXT, weather_condition(w->code, w->is_day));
    if (w->high.valid || w->low.valid) {
        lv_obj_t *hl = row_box(line, 6);
        if (w->high.valid) {
            icon(hl, ICON_AUP, 20, COL_WARN);
            degrees_text(s, sizeof s, w->high, fahrenheit);
            text(hl, FONT_TEXT, COL_TEXT, s);
        }
        if (w->low.valid) {
            lv_obj_t *dn = icon(hl, ICON_ADN, 20, COL_COOL);
            lv_obj_set_style_margin_left(dn, w->high.valid ? 10 : 0, 0);
            degrees_text(s, sizeof s, w->low, fahrenheit);
            text(hl, FONT_TEXT, COL_TEXT, s);
        }
    }
    if (home_show_wind(w)) {
        lv_obj_t *wc = row_box(line, 6);
        icon(wc, ICON_WIND, 24, COL_TEXT);
        snprintf(s, sizeof s, "%d %s", weather_speed(w->wind.v, mph), mph ? "mph" : "km/h");
        text(wc, FONT_TEXT, COL_TEXT, s);
    }
    if (home_show_aqi(w)) {   /* air quality, only when it is no longer good */
        weather_aqi_band_t band = weather_aqi_band(w->aqi.v);
        lv_color_t c = band == WEATHER_AQI_POOR ? COL_HOT : COL_WARN;
        lv_obj_t *ac = row_box(line, 6);
        icon(ac, ICON_AIR, 24, c);
        snprintf(s, sizeof s, "%d", w->aqi.v);
        text(ac, FONT_TEXT, c, s);
    }

    build_hours(w, fahrenheit, h12);
}

static void build_simple(const weather_rec_t *w, wstate_t state, bool fahrenheit, bool h12)
{
    int g_h = GLYPH_LARGE_PX;
    int nrow_h = lv_font_get_line_height(FONT_TEXT);
    int group = g_h + 14 + nrow_h;
    lv_obj_t *col = col_box(hp.right, 14, LV_FLEX_ALIGN_START);
    lv_obj_set_pos(col, RIGHT_X, PAD_TOP + (BOTTOM - PAD_TOP - group) / 2);

    lv_obj_t *top = row_box(col, 22);
    lv_obj_t *g = glyph_create(top);
    glyph_set(g, weather_glyph(w->code, w->is_day), state == W_LIVE);
    char s[24];
    if (w->temp.valid) {
        snprintf(s, sizeof s, "%d\xC2\xB0%s", weather_degrees(w->temp.v, fahrenheit), fahrenheit ? "F" : "C");
    } else {
        snprintf(s, sizeof s, "--");
    }
    text(top, FONT_VALUE, COL_TEXT, s);

    /* the low and the next sun event: the sunset by day, the sunrise after dark */
    lv_obj_t *info = row_box(col, 30);
    if (w->low.valid) {
        lv_obj_t *item = row_box(info, 8);
        icon(item, ICON_ADN, 24, COL_COOL);
        degrees_text(s, sizeof s, w->low, fahrenheit);
        text(item, FONT_TEXT, COL_TEXT, s);
    }
    bool sunset;
    opt_i16_t sun = home_sun_event(w, &sunset);
    if (sun.valid) {
        lv_obj_t *item = row_box(info, 8);
        icon(item, sunset ? ICON_SUNSET : ICON_SUNRISE, 24, COL_TEXT);
        minutes_text(s, sizeof s, sun, h12);
        text(item, FONT_TEXT, COL_TEXT, s);
    }
}

/* ---- the background ---- */

/* The mockup's six tints: a day and a night gradient per sky (docs/mockups/home.html), top to bottom. */
static const uint32_t TINTS[5][2][3] = {
    [HOME_SKY_CLEAR]  = {{0x14303F, 0x1D4558, 0x2B5A66}, {0x0D1020, 0x151934, 0x1E1B3D}},
    [HOME_SKY_CLOUDY] = {{0x1B2430, 0x2A3544, 0x3A4757}, {0x12151F, 0x1D2230, 0x2A3142}},
    [HOME_SKY_RAIN]   = {{0x141B2B, 0x1C2A3D, 0x26384A}, {0x0B111C, 0x121C2B, 0x1B2A3C}},
    [HOME_SKY_SNOW]   = {{0x1E2A3A, 0x2F4258, 0x41566E}, {0x131B29, 0x1C2A3F, 0x2A3B55}},
    [HOME_SKY_STORM]  = {{0x100E1E, 0x221A38, 0x33264D}, {0x0C0A16, 0x16112A, 0x241A3C}},
};

static void apply_tint(home_sky_t sky, bool dark)
{
    lv_color_t stops[3];
    for (int i = 0; i < 3; i++) {
        stops[i] = lv_color_hex(TINTS[sky][dark ? 1 : 0][i]);
    }
    /* The mockup's linear-gradient(160deg, a 0%, b 55%, c 100%), drawn straight down: a diagonal needs LVGL's
     * complex gradients, which cost CPU on every redraw of the screen. */
    static lv_grad_dsc_t grad;
    static const lv_opa_t opas[3] = {LV_OPA_COVER, LV_OPA_COVER, LV_OPA_COVER};
    static const uint8_t fracs[3] = {0, 140, 255};
    lv_grad_init_stops(&grad, stops, opas, fracs, 3);
    lv_grad_vertical_init(&grad);
    lv_obj_set_style_bg_grad(hp.tile, &grad, 0);
    lv_obj_set_style_bg_opa(hp.tile, LV_OPA_COVER, 0);
}

/* ---- refresh ---- */

typedef struct {
    bool    simple, h12, have;
    int8_t  hour, minute, weekday, month, day;
} clock_sig_t;

typedef struct {
    bool     simple, fahrenheit, mph, h12;
    uint8_t  state;
    uint16_t version;
    uint32_t age_min;   /* only while the age is shown, so the label changes once a minute */
} right_sig_t;

typedef struct {
    bool cpu, gpu, net, fahrenheit;
    int  cpu_pct, gpu_temp;
    int  rx10, tx10;   /* the rates in tenths, so a change too small to show does not rebuild */
} pc_sig_t;

static_assert(sizeof(clock_sig_t) <= sizeof hp.clock_sig, "grow clock_sig");
static_assert(sizeof(right_sig_t) <= sizeof hp.right_sig, "grow right_sig");
static_assert(sizeof(pc_sig_t) <= sizeof hp.pc_sig, "grow pc_sig");

void home_page_refresh(const store_t *store, uint32_t now_ms)
{
    if (hp.root == nullptr) {
        return;
    }
    const settings_t *set = hp.settings;
    bool simple = set->v.home_layout == HOME_SIMPLE;
    bool h12 = set->v.time_fmt == TIME_FMT_12H;
    bool fahrenheit = weather_use_fahrenheit(set);
    bool mph = weather_use_mph(set);

    weather_rec_t w = {};
    store_info_t winfo = {};
    bool have_w = store_read(store, STORE_WEATHER, &w, sizeof w, now_ms, &winfo);
    wstate_t wstate;
    if (!have_w) {
        wstate = now_ms < LOADING_MS ? W_LOADING : W_UNAVAILABLE;
    } else {
        wstate = winfo.freshness == REC_FRESH && winfo.src == SRC_LIVE ? W_LIVE : W_STALE;
    }

    /* background and dimming follow the weather record, whatever it holds */
    bool dark = have_w && home_is_dark(&w);
    home_sky_t sky = have_w && set->v.wx_bg ? home_sky(&w) : HOME_SKY_CLEAR;
    uint8_t tint_sig[4] = {sky, dark, 0, 0};
    if (changed(hp.tint_sig, &hp.have_tint, tint_sig, sizeof tint_sig)) {
        apply_tint(sky, dark);
        lv_obj_set_style_opa(hp.root, dark ? DARK_OPA : LV_OPA_COVER, 0);
    }

    /* clock and date */
    time_rec_t t = {};
    bool have_t = store_read(store, STORE_TIME, &t, sizeof t, now_ms, nullptr);
    clock_sig_t cs;
    memset(&cs, 0, sizeof cs);
    cs.simple = simple;
    cs.h12 = h12;
    cs.have = have_t;
    cs.hour = t.hour;
    cs.minute = t.minute;
    cs.weekday = t.weekday;
    cs.month = t.month;
    cs.day = t.day;
    if (changed(hp.clock_sig, &hp.have_clock, &cs, sizeof cs)) {
        build_clock(&t, have_t, simple, h12);
    }

    /* the PC line (Detail only): dropped while the PC is not linked */
    sys_rec_t sys = {};
    store_info_t sinfo = {};
    bool have_s = store_read(store, STORE_SYS, &sys, sizeof sys, now_ms, &sinfo);
    bool linked = have_s && sinfo.src != SRC_NONE && sinfo.freshness != REC_OFFLINE;
    pc_sig_t ps;
    memset(&ps, 0, sizeof ps);
    home_pc_t pc = home_pc(&sys, linked && !simple);
    ps.cpu = pc.cpu;
    ps.gpu = pc.gpu;
    ps.net = pc.net;
    ps.fahrenheit = fahrenheit;
    ps.cpu_pct = pc.cpu_pct;
    ps.gpu_temp = pc.gpu_temp;
    if (pc.net) {
        ps.rx10 = (int)(sys.net_rx.v * 10.0f);
        ps.tx10 = (int)(sys.net_tx.v * 10.0f);
    }
    if (changed(hp.pc_sig, &hp.have_pc, &ps, sizeof ps)) {
        build_pc(&pc, &sys, fahrenheit);
    }

    /* the top stocks (Detail only) */
    store_info_t kinfo = {};
    bool have_k = store_info(store, STORE_STOCKS, now_ms, &kinfo) && kinfo.src != SRC_NONE;
    uint8_t flags = (uint8_t)(have_k | simple << 1);
    if (!hp.have_stocks || kinfo.version != hp.stocks_version || flags != hp.stocks_flags) {
        hp.have_stocks = true;
        hp.stocks_version = kinfo.version;
        hp.stocks_flags = flags;
        layer_clear(hp.stocks);
        if (have_k && !simple && store_read(store, STORE_STOCKS, &hp.stocks_rec, sizeof hp.stocks_rec, now_ms, nullptr)) {
            build_stocks(&hp.stocks_rec);
        }
    }

    /* the weather */
    right_sig_t rs;
    memset(&rs, 0, sizeof rs);
    rs.simple = simple;
    rs.fahrenheit = fahrenheit;
    rs.mph = mph;
    rs.h12 = h12;
    rs.state = wstate;
    rs.version = have_w ? winfo.version : 0;
    bool aged = wstate == W_STALE && winfo.age_ms >= STALE_MARK_MS;
    rs.age_min = aged ? winfo.age_ms / 60'000 : 0;
    if (changed(hp.right_sig, &hp.have_right, &rs, sizeof rs)) {
        layer_clear(hp.right);
        layer_clear(hp.age);
        shimmer(wstate == W_LOADING);
        if (wstate == W_LOADING) {
            build_skeleton(simple);
        } else if (wstate == W_UNAVAILABLE) {
            build_unavailable();
        } else if (simple) {
            build_simple(&w, wstate, fahrenheit, h12);
        } else {
            build_detail(&w, wstate, fahrenheit, mph, h12, aged);
        }
        if (aged) {
            build_age(rs.age_min, simple);
        }
        if (wstate != W_LOADING) {
            lv_obj_set_style_opa(hp.right, wstate == W_STALE ? STALE_OPA : LV_OPA_COVER, 0);
        }
    }
}

void home_page_build(lv_obj_t *tile, settings_t *settings)
{
    memset(&hp, 0, sizeof hp);
    hp.settings = settings;
    hp.tile = tile;
    lv_obj_set_scrollable(tile, false);
    lv_obj_set_style_pad_all(tile, 0, 0);
    hp.root = box(tile, 0, LAYOUT_BAR_H, LAYOUT_SCREEN_W, LAYOUT_AREA_H);
    hp.clock = box(hp.root, 0, 0, LAYOUT_SCREEN_W, LAYOUT_AREA_H);
    hp.pc = box(hp.root, 0, 0, LAYOUT_SCREEN_W, LAYOUT_AREA_H);
    hp.stocks = box(hp.root, 0, 0, LAYOUT_SCREEN_W, LAYOUT_AREA_H);
    hp.right = box(hp.root, 0, 0, LAYOUT_SCREEN_W, LAYOUT_AREA_H);
    hp.age = box(hp.root, 0, 0, LAYOUT_SCREEN_W, LAYOUT_AREA_H);   /* above the weather, so it stays at full strength */
    apply_tint(HOME_SKY_CLEAR, false);
}
