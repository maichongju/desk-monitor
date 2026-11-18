#include "settings_page.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "city_screen.h"
#include "clockfmt.h"
#include "flights/flights.h"
#include "place/place.h"
#include "theme.h"
#include "version.h"
#include "layout.h"
#include "pair_page.h"
#include "printer_setup_page.h"
#include "wifi_page.h"
#include "wifi_screen.h"

/* Geometry for the 1280x452 screen, below the 40 px top bar (docs/mockups/settings.html). */
#define LIST_X      24
#define LIST_Y      LAYOUT_EDGE
#define LIST_W      320
#define LIST_H      LAYOUT_CONTENT_H          /* six rows of 65 px; the nine categories scroll */
#define LIST_ROW_H  (LIST_H / 6)
#define PANE_X      380
#define PANE_W      876
#define PANE_H      LAYOUT_CONTENT_H
#define ROW_H       64
#define TITLE_H     50
#define SEG_H       46
#define SEG_MIN_W   92
#define TOGGLE_W    68
#define TOGGLE_H    38
#define SLIDER_W    300

#define DEG         "\xC2\xB0"

typedef enum : uint8_t {
    CAT_WIFI,
    CAT_DISPLAY,
    CAT_TIME,
    CAT_UNITS,
    CAT_HOME,
    CAT_STOCKS,
    CAT_FLIGHTS,
    CAT_PAGES,
    CAT_ASSETS,
    CAT_PC,
    CAT_PRINTER,
    CAT_ABOUT,
    CAT_COUNT
} cat_t;

static const struct {
    icon_t      icon;
    const char *name;
} CATS[CAT_COUNT] = {
    [CAT_WIFI]    = {ICON_WIFI, "Wi-Fi"},
    [CAT_DISPLAY] = {ICON_SUNUV, "Display"},
    [CAT_TIME]    = {ICON_PIN, "Time & place"},
    [CAT_UNITS]   = {ICON_TEMP, "Units"},
    [CAT_HOME]    = {ICON_HOME, "Home"},
    [CAT_STOCKS]  = {ICON_TREND, "Stocks"},
    [CAT_FLIGHTS] = {ICON_PLANE, "Flights"},
    [CAT_PAGES]   = {ICON_PAGES, "Pages"},
    [CAT_ASSETS]  = {ICON_SD, "Assets"},
    [CAT_PC]      = {ICON_PC, "PC"},
    [CAT_PRINTER] = {ICON_PRINTER, "Printer"},
    [CAT_ABOUT]   = {ICON_INFO, "About"},
};

/* Time picker drums (docs/mockups/settings.html, hours picker): five rows of DRUM_ROW_H, the middle one selected. */
#define DRUM_ROWS   5
#define DRUM_ROW_H  54
#define DRUM_W      150
#define MIN_STEP    5

static struct {
    settings_t *settings;
    lv_obj_t   *root, *list, *pane, *picker;
    lv_obj_t   *cat_row[CAT_COUNT], *cat_icon[CAT_COUNT], *cat_text[CAT_COUNT], *cat_bar[CAT_COUNT];
    lv_obj_t   *bright_slider, *bright_pct;    /* only while the Display category is shown */
    lv_obj_t   *pick_title, *pick_hour, *pick_min, *pick_am, *pick_pm, *pick_ampm_col;
    bool        pick_built, pick_is24;   /* the hour drum has options, built for this format (a new roller holds placeholders) */
    const char *pick_key;
    manual_clock_t *clock;   /* nullptr: Clock Manual has no Set time row */
    lv_obj_t   *settime, *st_year, *st_month, *st_day, *st_hour, *st_min, *st_am_w, *st_pm_w, *st_ampm_col;
    bool        st_pm, st_is24;
    cat_t       cat;
    bool        rebuild_pending;
    city_search_t *search;   /* nullptr: no way to search yet, so Manual has no City row */
} sp;

static uint32_t now_ms(void)
{
    return lv_tick_get();
}

/* ---- small builders ---- */

static lv_obj_t *box(lv_obj_t *parent, int w, int h)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_scrollable(o, false);
    lv_obj_set_clickable(o, false);
    lv_obj_set_size(o, w, h);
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

static void line_below(lv_obj_t *o)
{
    lv_obj_set_style_border_side(o, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_width(o, 1, 0);
    lv_obj_set_style_border_color(o, COL_LINE, 0);
    lv_obj_set_style_border_opa(o, LV_OPA_COVER, 0);
}

static bool use24(void)
{
    /* Auto follows the country of the location; there is no location yet, so Auto is 24 hour. */
    return sp.settings->v.time_fmt != TIME_FMT_12H;
}

static void fmt_minutes(char *out, size_t n, int32_t minutes)
{
    char t[16], suf[4];
    clockfmt_time(t, sizeof t, suf, sizeof suf, (int)(minutes / 60), (int)(minutes % 60), use24());
    snprintf(out, n, suf[0] ? "%s %s" : "%s", t, suf);
}

static int32_t value_of(const char *key)
{
    int32_t v = 0;
    settings_get(sp.settings, key, &v);
    return v;
}

/* ---- controls ---- */

static void seg_clicked(lv_event_t *e)
{
    lv_obj_t *cell = lv_event_get_current_target_obj(e);
    const char *key = lv_obj_get_user_data(lv_obj_get_parent(cell));
    settings_set(sp.settings, key, (int32_t)(intptr_t)lv_obj_get_user_data(cell), now_ms());
}

/* A bordered strip of choices; `key` is the setting the choice writes to. */
static lv_obj_t *seg(lv_obj_t *parent, const char *key, const char *const *names, const int32_t *values, int n)
{
    int32_t cur = value_of(key);
    lv_obj_t *s = box(parent, LV_SIZE_CONTENT, SEG_H);
    lv_obj_set_flex_flow(s, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_radius(s, 10, 0);
    lv_obj_set_style_clip_corner(s, true, 0);
    lv_obj_set_style_border_width(s, 1, 0);
    lv_obj_set_style_border_color(s, COL_LINE, 0);
    lv_obj_set_style_border_opa(s, LV_OPA_COVER, 0);
    lv_obj_set_user_data(s, (void *)key);
    for (int i = 0; i < n; i++) {
        bool on = values[i] == cur;
        lv_obj_t *c = box(s, LV_SIZE_CONTENT, SEG_H - 2);
        lv_obj_set_style_min_width(c, SEG_MIN_W, 0);
        lv_obj_set_style_pad_hor(c, 16, 0);
        lv_obj_set_flex_flow(c, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(c, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        if (i > 0) {
            lv_obj_set_style_border_side(c, LV_BORDER_SIDE_LEFT, 0);
            lv_obj_set_style_border_width(c, 1, 0);
            lv_obj_set_style_border_color(c, COL_LINE, 0);
            lv_obj_set_style_border_opa(c, LV_OPA_COVER, 0);
        }
        if (on) {
            lv_obj_set_style_bg_color(c, COL_COOL, 0);
            lv_obj_set_style_bg_opa(c, LV_OPA_20, 0);
        }
        lv_obj_set_user_data(c, (void *)(intptr_t)values[i]);
        lv_obj_set_clickable(c, true);
        lv_obj_add_event_cb(c, seg_clicked, LV_EVENT_CLICKED, NULL);
        text(c, FONT_TEXT, on ? COL_TEXT : COL_DIM, names[i]);
    }
    return s;
}

static void toggle_clicked(lv_event_t *e)
{
    lv_obj_t *t = lv_event_get_current_target_obj(e);
    const char *key = lv_obj_get_user_data(t);
    settings_set(sp.settings, key, !value_of(key), now_ms());
}

static lv_obj_t *toggle(lv_obj_t *parent, const char *key)
{
    bool on = value_of(key) != 0;
    lv_obj_t *t = box(parent, TOGGLE_W, TOGGLE_H);
    lv_obj_set_style_radius(t, TOGGLE_H / 2, 0);
    lv_obj_set_style_bg_color(t, on ? COL_COOL : lv_color_mix(COL_TEXT, COL_BG, 36), 0);
    lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
    lv_obj_set_user_data(t, (void *)key);
    lv_obj_set_clickable(t, true);
    lv_obj_add_event_cb(t, toggle_clicked, LV_EVENT_CLICKED, NULL);
    lv_obj_t *knob = box(t, 30, 30);
    lv_obj_set_pos(knob, on ? 34 : 4, 4);
    lv_obj_set_style_radius(knob, 15, 0);
    lv_obj_set_style_bg_color(knob, on ? lv_color_hex(0x06101C) : COL_TEXT, 0);
    lv_obj_set_style_bg_opa(knob, LV_OPA_COVER, 0);
    return t;
}

static void bright_changed(lv_event_t *e)
{
    (void)e;
    settings_set(sp.settings, "disp.bright", lv_slider_get_value(sp.bright_slider), now_ms());
}

/* ---- rows ---- */

static lv_obj_t *title(lv_obj_t *pane, const char *name)
{
    lv_obj_t *t = box(pane, PANE_W, TITLE_H);
    lv_obj_align(text(t, FONT_TEXT, COL_DIM, name), LV_ALIGN_LEFT_MID, 0, 0);
    return t;
}

/* A 64 px row with its name on the left; the caller aligns the control to the right. `line` draws the
 * hairline under it (off when a grey note follows). */
static lv_obj_t *row(lv_obj_t *pane, const char *name, bool line)
{
    lv_obj_t *r = box(pane, PANE_W, ROW_H);
    if (line) {
        line_below(r);
    }
    lv_obj_align(text(r, FONT_TEXT, COL_TEXT, name), LV_ALIGN_LEFT_MID, 0, 0);
    return r;
}

static void seg_row(lv_obj_t *pane, const char *name, const char *key, const char *const *names,
                    const int32_t *values, int n, bool line)
{
    lv_obj_t *r = row(pane, name, line);
    lv_obj_align(seg(r, key, names, values, n), LV_ALIGN_RIGHT_MID, 0, 0);
}

static void toggle_row(lv_obj_t *pane, const char *name, const char *key, bool line)
{
    lv_obj_t *r = row(pane, name, line);
    lv_obj_align(toggle(r, key), LV_ALIGN_RIGHT_MID, 0, 0);
}

static void value_row(lv_obj_t *pane, const char *name, const char *value)
{
    lv_obj_t *r = row(pane, name, true);
    lv_obj_align(text(r, FONT_LABEL, COL_DIM, value), LV_ALIGN_RIGHT_MID, 0, 0);
}

/* ---- time picker (the hours rows open it) ---- */

/* The shown hour (0 to 23, or 1 to 12 with AM and PM) to and from the drum row. */
static int hour_row(int h24h, bool h24)
{
    return h24 ? h24h : (h24h % 12 ? h24h % 12 : 12) - 1;
}

/* Fills both drums and the AM and PM words from the setting. */
static void picker_refresh(void)
{
    if (!sp.pick_key) {
        return;
    }
    int32_t v = value_of(sp.pick_key);
    int h = (int)(v / 60), m = (int)(v % 60);
    bool h24 = use24();
    if (!sp.pick_built || h24 != sp.pick_is24) {
        char opts[24 * 3 + 1];
        size_t n = 0;
        for (int i = 0; i < (h24 ? 24 : 12); i++) {
            n += (size_t)snprintf(opts + n, sizeof opts - n, i ? "\n" : "");
            n += (size_t)snprintf(opts + n, sizeof opts - n, h24 ? "%02d" : "%d", h24 ? i : i + 1);
        }
        lv_roller_set_options(sp.pick_hour, opts, LV_ROLLER_MODE_INFINITE);
        sp.pick_is24 = h24;
        sp.pick_built = true;
    }
    lv_roller_set_selected(sp.pick_hour, (uint32_t)hour_row(h, h24), LV_ANIM_OFF);
    lv_roller_set_selected(sp.pick_min, (uint32_t)((m + MIN_STEP / 2) / MIN_STEP % (60 / MIN_STEP)), LV_ANIM_OFF);
    bool pm = h >= 12;
    lv_obj_set_style_text_color(sp.pick_am, pm ? COL_FAINT : COL_TEXT, 0);
    lv_obj_set_style_text_color(sp.pick_pm, pm ? COL_TEXT : COL_FAINT, 0);
    lv_obj_set_hidden(sp.pick_ampm_col, h24);
}

/* A drum moved: write the time its rows now show. Changes apply at once. */
static void picker_drum_changed(lv_event_t *e)
{
    (void)e;
    int32_t v = value_of(sp.pick_key);
    bool pm = v / 60 >= 12;
    int hr = (int)lv_roller_get_selected(sp.pick_hour);
    int h = sp.pick_is24 ? hr : (hr + 1) % 12 + (pm ? 12 : 0);
    int m = (int)lv_roller_get_selected(sp.pick_min) * MIN_STEP;
    settings_set(sp.settings, sp.pick_key, h * 60 + m, now_ms());
    picker_refresh();
}

static void picker_ampm_clicked(lv_event_t *e)
{
    bool pm = lv_event_get_user_data(e) != NULL;
    int32_t v = value_of(sp.pick_key);
    int h = (int)(v / 60), m = (int)(v % 60);
    if ((h >= 12) != pm) {
        h = (h + 12) % 24;
        settings_set(sp.settings, sp.pick_key, h * 60 + m, now_ms());
    }
    picker_refresh();
}

/* The picker has no background of its own (the screen is a gradient), so the pane is hidden behind it. */
static void picker_show(bool on)
{
    lv_obj_set_hidden(sp.picker, !on);
    lv_obj_set_hidden(sp.pane, on);
}

static void picker_close(lv_event_t *e)
{
    (void)e;
    sp.pick_key = NULL;
    picker_show(false);
}

static void hours_clicked(lv_event_t *e)
{
    lv_obj_t *chip = lv_event_get_current_target_obj(e);
    sp.pick_key = lv_obj_get_user_data(chip);
    lv_label_set_text(sp.pick_title, (const char *)lv_event_get_user_data(e));
    picker_refresh();
    picker_show(true);
}

/* One drum: a transparent roller with the rows dim and the middle one big and bright, and a caption under it. */
static lv_obj_t *drum(lv_obj_t *parent, const char *caption, const char *options, int width, lv_event_cb_t changed,
                      lv_roller_mode_t mode)
{
    lv_obj_t *col = box(parent, width, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(col, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(col, 10, 0);

    lv_obj_t *r = lv_roller_create(col);
    lv_obj_remove_style_all(r);
    if (options) {
        lv_roller_set_options(r, options, mode);
    }
    lv_obj_set_width(r, width);
    lv_obj_set_style_text_font(r, FONT_VALUE, LV_PART_MAIN);
    lv_obj_set_style_text_color(r, COL_DIM, LV_PART_MAIN);
    lv_obj_set_style_text_align(r, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_style_text_line_space(r, DRUM_ROW_H - lv_font_get_line_height(FONT_VALUE), LV_PART_MAIN);
    lv_obj_set_style_text_font(r, FONT_DRUM, LV_PART_SELECTED);
    lv_obj_set_style_text_color(r, COL_TEXT, LV_PART_SELECTED);
    lv_obj_set_style_text_align(r, LV_TEXT_ALIGN_CENTER, LV_PART_SELECTED);
    lv_roller_set_visible_row_count(r, DRUM_ROWS);   /* after the line space: it sizes the roller from it */
    if (changed) {
        lv_obj_add_event_cb(r, changed, LV_EVENT_VALUE_CHANGED, NULL);
    }

    text(col, FONT_LABEL, COL_DIM, caption);
    return r;
}

/* AM and PM as two stacked words, level with the drums' middle rows. */
static lv_obj_t *ampm_word(lv_obj_t *col, const char *word, bool pm, lv_event_cb_t clicked)
{
    lv_obj_t *w = box(col, LV_SIZE_CONTENT, DRUM_ROW_H);
    lv_obj_set_style_pad_hor(w, 10, 0);
    lv_obj_set_clickable(w, true);
    lv_obj_add_event_cb(w, clicked, LV_EVENT_CLICKED, (void *)(intptr_t)pm);
    lv_obj_t *l = text(w, FONT_DATE, COL_FAINT, word);
    lv_obj_center(l);
    return l;
}

static void build_picker(void)
{
    sp.picker = box(sp.root, PANE_W, PANE_H);
    lv_obj_set_pos(sp.picker, PANE_X, LIST_Y);
    lv_obj_set_clickable(sp.picker, true);   /* swallows taps so nothing behind it reacts */

    lv_obj_t *back = box(sp.picker, 56, TITLE_H);
    lv_obj_set_clickable(back, true);
    lv_obj_add_event_cb(back, picker_close, LV_EVENT_CLICKED, NULL);
    lv_obj_align(icon(back, ICON_BACK, 24, COL_DIM), LV_ALIGN_LEFT_MID, 0, 0);
    sp.pick_title = text(sp.picker, FONT_TEXT, COL_DIM, "");
    lv_obj_set_pos(sp.pick_title, 44, 13);

    /* Hour, colon, minute and (12 hour only) AM and PM in one centred row; hiding AM and PM recentres the rest. */
    lv_obj_t *row = box(sp.picker, PANE_W, DRUM_ROWS * DRUM_ROW_H + 40);
    lv_obj_set_pos(row, 0, TITLE_H + 6);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_column(row, 26, 0);

    sp.pick_hour = drum(row, "Hour", NULL, DRUM_W, picker_drum_changed, LV_ROLLER_MODE_INFINITE);
    /* The colon is two dots: the digit fonts have no colon glyph at this size. */
    lv_obj_t *colon = box(row, 8, DRUM_ROWS * DRUM_ROW_H);
    for (int i = 0; i < 2; i++) {
        lv_obj_t *dot = box(colon, 8, 8);
        lv_obj_set_pos(dot, 0, DRUM_ROWS * DRUM_ROW_H / 2 - 18 + i * 28);
        lv_obj_set_style_radius(dot, 4, 0);
        lv_obj_set_style_bg_color(dot, COL_DIM, 0);
        lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
    }
    char mins[12 * 3 + 1] = "";
    for (int i = 0; i < 60 / MIN_STEP; i++) {
        char one[4];
        snprintf(one, sizeof one, "%02d", i * MIN_STEP);
        strcat(mins, i ? "\n" : "");
        strcat(mins, one);
    }
    sp.pick_min = drum(row, "Minute", mins, DRUM_W, picker_drum_changed, LV_ROLLER_MODE_INFINITE);

    sp.pick_ampm_col = box(row, LV_SIZE_CONTENT, 2 * DRUM_ROW_H);
    lv_obj_set_style_margin_left(sp.pick_ampm_col, 34, 0);
    lv_obj_set_style_margin_top(sp.pick_ampm_col, (DRUM_ROWS * DRUM_ROW_H) / 2 - DRUM_ROW_H, 0);
    lv_obj_set_flex_flow(sp.pick_ampm_col, LV_FLEX_FLOW_COLUMN);
    sp.pick_am = ampm_word(sp.pick_ampm_col, "AM", false, picker_ampm_clicked);
    sp.pick_pm = ampm_word(sp.pick_ampm_col, "PM", true, picker_ampm_clicked);

    lv_obj_set_hidden(sp.picker, true);
}

static void request_rebuild(void);

/* ---- Set time (Clock Manual): the date and time as it reads on the wall, in five drums ---- */

static void settime_show(bool on)
{
    lv_obj_set_hidden(sp.settime, !on);
    lv_obj_set_hidden(sp.pane, on);
}

static void settime_close(lv_event_t *e)
{
    (void)e;
    settime_show(false);
}

static void settime_fill_days(int year, int month, int day)
{
    int  n = manual_clock_days_in_month(year, month);
    char opts[31 * 3 + 1];
    size_t len = 0;
    for (int i = 1; i <= n; i++) {
        len += (size_t)snprintf(opts + len, sizeof opts - len, i > 1 ? "\n%02d" : "%02d", i);
    }
    lv_roller_set_options(sp.st_day, opts, LV_ROLLER_MODE_INFINITE);
    lv_roller_set_selected(sp.st_day, (uint32_t)(day > n ? n : day) - 1, LV_ANIM_OFF);
}

static void settime_fill_hours(bool h24)
{
    char   opts[24 * 3 + 1];
    size_t len = 0;
    for (int i = 0; i < (h24 ? 24 : 12); i++) {
        len += (size_t)snprintf(opts + len, sizeof opts - len, i ? (h24 ? "\n%02d" : "\n%d") : (h24 ? "%02d" : "%d"),
                                h24 ? i : i + 1);
    }
    lv_roller_set_options(sp.st_hour, opts, LV_ROLLER_MODE_INFINITE);
}

static void settime_paint_ampm(bool pm, bool h24)
{
    lv_obj_set_style_text_color(sp.st_am_w, pm ? COL_FAINT : COL_TEXT, 0);
    lv_obj_set_style_text_color(sp.st_pm_w, pm ? COL_TEXT : COL_FAINT, 0);
    lv_obj_set_hidden(sp.st_ampm_col, h24);
}

/* The drums show these; the Set button reads them back. */
static void settime_load(const wall_time_t *t)
{
    bool h24 = use24();
    lv_roller_set_selected(sp.st_year, (uint32_t)(t->year - MANUAL_CLOCK_YEAR_MIN), LV_ANIM_OFF);
    lv_roller_set_selected(sp.st_month, (uint32_t)(t->month - 1), LV_ANIM_OFF);
    settime_fill_days(t->year, t->month, t->day);
    settime_fill_hours(h24);
    lv_roller_set_selected(sp.st_hour, (uint32_t)hour_row(t->hour, h24), LV_ANIM_OFF);
    lv_roller_set_selected(sp.st_min, (uint32_t)t->minute, LV_ANIM_OFF);
    sp.st_pm = t->hour >= 12;
    sp.st_is24 = h24;
    settime_paint_ampm(sp.st_pm, h24);
}

static void settime_day_options_follow(lv_event_t *e)
{
    (void)e;
    int year = MANUAL_CLOCK_YEAR_MIN + (int)lv_roller_get_selected(sp.st_year);
    int month = (int)lv_roller_get_selected(sp.st_month) + 1;
    int day = (int)lv_roller_get_selected(sp.st_day) + 1;
    if (manual_clock_days_in_month(year, month) != (int)lv_roller_get_option_count(sp.st_day)) {
        settime_fill_days(year, month, day);
    }
}

static void settime_ampm_clicked(lv_event_t *e)
{
    sp.st_pm = lv_event_get_user_data(e) != NULL;
    settime_paint_ampm(sp.st_pm, sp.st_is24);
}

/* The wall time the drums show now. */
static wall_time_t settime_read(void)
{
    wall_time_t t = {};
    t.year = MANUAL_CLOCK_YEAR_MIN + (int)lv_roller_get_selected(sp.st_year);
    t.month = (int)lv_roller_get_selected(sp.st_month) + 1;
    t.day = (int)lv_roller_get_selected(sp.st_day) + 1;
    int hr = (int)lv_roller_get_selected(sp.st_hour);
    t.hour = sp.st_is24 ? hr : (hr + 1) % 12 + (sp.st_pm ? 12 : 0);
    t.minute = (int)lv_roller_get_selected(sp.st_min);
    return t;
}

static void settime_apply(lv_event_t *e)
{
    (void)e;
    wall_time_t t = settime_read();
    if (sp.clock && manual_clock_set(sp.clock, &t)) {
        settime_show(false);
        request_rebuild();   /* the Set time row shows the new value */
    }
}

static void settime_open(lv_event_t *e)
{
    (void)e;
    wall_time_t t = {.year = 2026, .month = 1, .day = 1, .hour = 12, .minute = 0};
    if (sp.clock) {
        wall_time_t now;
        if (manual_clock_get(sp.clock, &now)) {
            t = now;
        }
    }
    settime_load(&t);
    settime_show(true);
}

static void build_settime(void)
{
    sp.settime = box(sp.root, PANE_W, PANE_H);
    lv_obj_set_pos(sp.settime, PANE_X, LIST_Y);
    lv_obj_set_clickable(sp.settime, true);

    lv_obj_t *back = box(sp.settime, 56, TITLE_H);
    lv_obj_set_clickable(back, true);
    lv_obj_add_event_cb(back, settime_close, LV_EVENT_CLICKED, NULL);
    lv_obj_align(icon(back, ICON_BACK, 24, COL_DIM), LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_set_pos(text(sp.settime, FONT_TEXT, COL_DIM, "Set time"), 44, 13);

    /* The cyan check sets the clock and goes back; the back arrow cancels. */
    lv_obj_t *set = box(sp.settime, LV_SIZE_CONTENT, SEG_H);
    lv_obj_set_style_pad_hor(set, 18, 0);
    lv_obj_set_style_radius(set, 10, 0);
    lv_obj_set_style_bg_color(set, COL_COOL, 0);
    lv_obj_set_style_bg_opa(set, LV_OPA_COVER, 0);
    lv_obj_set_flex_flow(set, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(set, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(set, 10, 0);
    lv_obj_set_clickable(set, true);
    lv_obj_add_event_cb(set, settime_apply, LV_EVENT_CLICKED, NULL);
    icon(set, ICON_CHECK, 24, lv_color_hex(0x06101C));
    text(set, FONT_TEXT, lv_color_hex(0x06101C), "Set");
    lv_obj_align(set, LV_ALIGN_TOP_RIGHT, 0, 2);

    lv_obj_t *row = box(sp.settime, PANE_W, DRUM_ROWS * DRUM_ROW_H + 40);
    lv_obj_set_pos(row, 0, TITLE_H + 6);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_column(row, 14, 0);

    char years[(MANUAL_CLOCK_YEAR_MAX - MANUAL_CLOCK_YEAR_MIN + 1) * 5 + 1] = "";
    size_t len = 0;
    for (int y = MANUAL_CLOCK_YEAR_MIN; y <= MANUAL_CLOCK_YEAR_MAX; y++) {
        len += (size_t)snprintf(years + len, sizeof years - len, y > MANUAL_CLOCK_YEAR_MIN ? "\n%d" : "%d", y);
    }
    char months[12 * 3 + 1] = "";
    len = 0;
    for (int m = 1; m <= 12; m++) {
        len += (size_t)snprintf(months + len, sizeof months - len, m > 1 ? "\n%02d" : "%02d", m);
    }
    char mins[60 * 3 + 1] = "";
    len = 0;
    for (int m = 0; m < 60; m++) {
        len += (size_t)snprintf(mins + len, sizeof mins - len, m ? "\n%02d" : "%02d", m);
    }

    sp.st_year = drum(row, "Year", years, 140, settime_day_options_follow, LV_ROLLER_MODE_NORMAL);
    sp.st_month = drum(row, "Month", months, 90, settime_day_options_follow, LV_ROLLER_MODE_INFINITE);
    sp.st_day = drum(row, "Day", "01", 90, NULL, LV_ROLLER_MODE_INFINITE);
    (void)box(row, 26, 1);   /* a wider gap between the date and the time */
    sp.st_hour = drum(row, "Hour", "00", 90, NULL, LV_ROLLER_MODE_INFINITE);
    lv_obj_t *colon = box(row, 8, DRUM_ROWS * DRUM_ROW_H);
    for (int i = 0; i < 2; i++) {
        lv_obj_t *dot = box(colon, 8, 8);
        lv_obj_set_pos(dot, 0, DRUM_ROWS * DRUM_ROW_H / 2 - 18 + i * 28);
        lv_obj_set_style_radius(dot, 4, 0);
        lv_obj_set_style_bg_color(dot, COL_DIM, 0);
        lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
    }
    sp.st_min = drum(row, "Minute", mins, 90, NULL, LV_ROLLER_MODE_INFINITE);

    sp.st_ampm_col = box(row, LV_SIZE_CONTENT, 2 * DRUM_ROW_H);
    lv_obj_set_style_margin_left(sp.st_ampm_col, 14, 0);
    lv_obj_set_style_margin_top(sp.st_ampm_col, (DRUM_ROWS * DRUM_ROW_H) / 2 - DRUM_ROW_H, 0);
    lv_obj_set_flex_flow(sp.st_ampm_col, LV_FLEX_FLOW_COLUMN);
    sp.st_am_w = ampm_word(sp.st_ampm_col, "AM", false, settime_ampm_clicked);
    sp.st_pm_w = ampm_word(sp.st_ampm_col, "PM", true, settime_ampm_clicked);

    lv_obj_set_hidden(sp.settime, true);
}

/* A bordered, tappable time that opens the picker. */
static lv_obj_t *time_chip(lv_obj_t *parent, const char *key, const char *what, bool enabled)
{
    char buf[24];
    fmt_minutes(buf, sizeof buf, value_of(key));
    lv_obj_t *c = box(parent, LV_SIZE_CONTENT, SEG_H);
    lv_obj_set_style_min_width(c, SEG_MIN_W, 0);
    lv_obj_set_style_pad_hor(c, 16, 0);
    lv_obj_set_style_radius(c, 10, 0);
    lv_obj_set_style_border_width(c, 1, 0);
    lv_obj_set_style_border_color(c, COL_LINE, 0);
    lv_obj_set_style_border_opa(c, LV_OPA_COVER, 0);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_user_data(c, (void *)key);
    text(c, FONT_TEXT, COL_TEXT, buf);
    if (enabled) {
        lv_obj_set_clickable(c, true);
        lv_obj_add_event_cb(c, hours_clicked, LV_EVENT_CLICKED, (void *)what);
    }
    return c;
}

static void hours_row(lv_obj_t *pane, const char *from_key, const char *to_key, const char *from_what,
                      const char *to_what, bool enabled)
{
    /* A sub-row of the toggle above it: indented, dim label, an elbow line up to the toggle. */
    lv_obj_t *r = box(pane, PANE_W, ROW_H);
    line_below(r);
    lv_obj_align(text(r, FONT_TEXT, COL_DIM, "Hours"), LV_ALIGN_LEFT_MID, 44, 0);
    lv_obj_t *elbow = box(r, 18, 42);
    lv_obj_set_pos(elbow, 14, -10);
    lv_obj_set_style_radius(elbow, 8, 0);
    lv_obj_set_style_border_side(elbow, (lv_border_side_t)(LV_BORDER_SIDE_LEFT | LV_BORDER_SIDE_BOTTOM), 0);
    lv_obj_set_style_border_width(elbow, 2, 0);
    lv_obj_set_style_border_color(elbow, COL_FAINT, 0);
    lv_obj_set_style_border_opa(elbow, LV_OPA_COVER, 0);
    lv_obj_t *grp = box(r, LV_SIZE_CONTENT, SEG_H);
    lv_obj_set_flex_flow(grp, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(grp, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(grp, 12, 0);
    lv_obj_align(grp, LV_ALIGN_RIGHT_MID, 0, 0);
    time_chip(grp, from_key, from_what, enabled);
    icon(grp, ICON_CHEV, 20, COL_DIM);
    time_chip(grp, to_key, to_what, enabled);
    if (!enabled) {
        lv_obj_set_style_opa(r, 97, 0);   /* about 38 percent, as in the mockup */
    }
}

/* ---- categories ---- */

static void page_display(lv_obj_t *pane)
{
    static const char *const sleep_names[] = {"1 min", "5 min", "15 min", "Never"};
    static const int32_t sleep_values[] = {60, 300, 900, 0};

    title(pane, "Display");
    lv_obj_t *r = row(pane, "Brightness", true);
    lv_obj_t *grp = box(r, LV_SIZE_CONTENT, ROW_H);
    lv_obj_set_flex_flow(grp, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(grp, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(grp, 18, 0);
    lv_obj_align(grp, LV_ALIGN_RIGHT_MID, 0, 0);
    icon(grp, ICON_SUNUV, 20, COL_DIM);

    sp.bright_slider = lv_slider_create(grp);
    lv_obj_set_size(sp.bright_slider, SLIDER_W, 8);
    lv_obj_set_ext_click_area(sp.bright_slider, 20);
    lv_slider_set_range(sp.bright_slider, 5, 100);
    lv_slider_set_value(sp.bright_slider, sp.settings->v.brightness, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(sp.bright_slider, lv_color_mix(COL_TEXT, COL_BG, 36), LV_PART_MAIN);
    lv_obj_set_style_bg_color(sp.bright_slider, COL_COOL, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(sp.bright_slider, COL_TEXT, LV_PART_KNOB);
    lv_obj_set_style_pad_all(sp.bright_slider, 11, LV_PART_KNOB);
    lv_obj_add_event_cb(sp.bright_slider, bright_changed, LV_EVENT_VALUE_CHANGED, NULL);

    sp.bright_pct = text(grp, FONT_TEXT, COL_TEXT, "");
    lv_obj_set_width(sp.bright_pct, 80);                       /* "100%" is about 66 px wide; 64 wrapped it */
    lv_label_set_long_mode(sp.bright_pct, LV_LABEL_LONG_MODE_CLIP);
    lv_obj_set_style_text_align(sp.bright_pct, LV_TEXT_ALIGN_RIGHT, 0);
    lv_label_set_text_fmt(sp.bright_pct, "%d%%", (int)sp.settings->v.brightness);

    seg_row(pane, "Sleep after", "disp.sleep", sleep_names, sleep_values, 4, true);
    toggle_row(pane, "Auto turn off", "disp.autooff", false);
    hours_row(pane, "disp.off_from", "disp.off_to", "Auto turn off, from", "Auto turn off, until",
              sp.settings->v.auto_off != 0);
}

static void city_row_clicked(lv_event_t *e)
{
    (void)e;
    if (sp.search) {
        city_screen_open(sp.search);
    }
}

/* The city, always shown. Enabled (Manual): bright name, a chevron, and a tap opens the search screen.
 * Disabled (Auto): the found name in grey, no chevron, no tap. */
static void city_row(lv_obj_t *pane, const char *label, const char *hint, bool enabled)
{
    lv_obj_t *r = row(pane, "City", true);
    if (enabled) {
        lv_obj_set_clickable(r, true);
        lv_obj_add_event_cb(r, city_row_clicked, LV_EVENT_CLICKED, NULL);
        lv_obj_align(icon(r, ICON_CHEV, 24, COL_DIM), LV_ALIGN_RIGHT_MID, 0, 0);
    }
    bool bright = enabled && label != nullptr;
    lv_obj_t *v = text(r, FONT_TEXT, bright ? COL_TEXT : COL_DIM, label ? label : hint);
    lv_obj_set_style_max_width(v, 560, 0);
    lv_label_set_long_mode(v, LV_LABEL_LONG_DOT);
    lv_obj_align(v, LV_ALIGN_RIGHT_MID, enabled ? -38 : 0, 0);
}

/* A grey explanation under a row. */
static void note(lv_obj_t *pane, const char *s)
{
    lv_obj_t *l = text(pane, FONT_LABEL, COL_DIM, s);
    lv_obj_set_width(l, PANE_W);
    lv_obj_set_style_pad_ver(l, 8, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
    line_below(l);
}

/* The manual time, always shown; a tap opens the Set time screen. */
static void set_time_row(lv_obj_t *pane, const char *value, bool enabled)
{
    lv_obj_t *r = row(pane, "Set time", true);
    if (enabled) {
        lv_obj_set_clickable(r, true);
        lv_obj_add_event_cb(r, settime_open, LV_EVENT_CLICKED, NULL);
        lv_obj_align(icon(r, ICON_CHEV, 24, COL_DIM), LV_ALIGN_RIGHT_MID, 0, 0);
    }
    lv_obj_align(text(r, FONT_TEXT, COL_DIM, value), LV_ALIGN_RIGHT_MID, enabled ? -38 : 0, 0);
}

static void page_time(lv_obj_t *pane)
{
    static const char *const names[] = {"Auto", "24 h", "12 h"};
    static const int32_t values[] = {TIME_FMT_AUTO, TIME_FMT_24H, TIME_FMT_12H};

    static const char *const loc_names[] = {"Auto", "Manual"};
    static const int32_t loc_values[] = {1, 0};

    title(pane, "Time & place");
    seg_row(pane, "Location", "loc.auto", loc_names, loc_values, 2, true);
    place_info_t saved;
    char label[PLACE_NAME_MAX * 3];
    bool have = settings_get_place(sp.settings, &saved);
    if (have) {
        (void)place_label(&saved, label, sizeof label);
    }
    bool manual = !sp.settings->v.loc_auto;
    city_row(pane, have ? label : nullptr, manual ? "Choose a city" : "Locating...", manual && sp.search);
    seg_row(pane, "Time format", "time.fmt", names, values, 3, true);

    static const char *const clk_names[] = {"Network", "Manual"};
    static const int32_t clk_values[] = {0, 1};
    seg_row(pane, "Clock", "clk.manual", clk_names, clk_values, 2, true);
    if (sp.settings->v.clock_manual) {
        char when[40] = "Not set";
        wall_time_t t;
        if (sp.clock && manual_clock_get(sp.clock, &t)) {
            char tm[24];
            fmt_minutes(tm, sizeof tm, t.hour * 60 + t.minute);
            snprintf(when, sizeof when, "%04d-%02d-%02d %s", t.year, t.month, t.day, tm);
        }
        set_time_row(pane, when, sp.clock != nullptr);
        note(pane, "Runs on its own and is not corrected, so it can drift. Not kept when power is lost.");
    } else {
        note(pane, "Time from the internet, checked at start and every day.");
    }
}

static void page_units(lv_obj_t *pane)
{
    static const char *const t_names[] = {"Auto", DEG "C", DEG "F"};
    static const int32_t t_values[] = {TEMP_AUTO, TEMP_C, TEMP_F};
    static const char *const w_names[] = {"Auto", "km/h", "mph"};
    static const int32_t w_values[] = {WIND_AUTO, WIND_KMH, WIND_MPH};

    title(pane, "Units");
    seg_row(pane, "Temperature", "u.temp", t_names, t_values, 3, true);
    seg_row(pane, "Wind", "u.wind", w_names, w_values, 3, true);
}

static void page_home(lv_obj_t *pane)
{
    static const char *const names[] = {"Detail", "Simple"};
    static const int32_t values[] = {HOME_DETAIL, HOME_SIMPLE};

    static const char *const col_names[] = {"2", "3"};
    static const int32_t col_values[] = {2, 3};

    title(pane, "Home");
    seg_row(pane, "Columns", "home.cols", col_names, col_values, 2, true);
    /* Layout (Detail or Simple) belongs to two columns: greyed and not tappable while 3 is chosen, its choice kept */
    lv_obj_t *lay = row(pane, "Layout", true);
    lv_obj_t *lay_seg = seg(lay, "home.layout", names, values, 2);
    lv_obj_align(lay_seg, LV_ALIGN_RIGHT_MID, 0, 0);
    if (sp.settings->v.home_cols != 2) {
        lv_obj_set_style_opa(lay, 97, 0);   /* about 38 percent, as in the mockup */
        for (uint32_t i = 0; i < lv_obj_get_child_count(lay_seg); i++) {
            lv_obj_set_clickable(lv_obj_get_child(lay_seg, (int32_t)i), false);
        }
    }
    toggle_row(pane, "Weather background", "home.wxbg", true);
    toggle_row(pane, "Auto bedside screen", "home.bed", false);
    hours_row(pane, "home.bed_from", "home.bed_to", "Bedside screen, from", "Bedside screen, until",
              sp.settings->v.bed_on != 0);
}

/* Yahoo is the only provider built so far, so the Data source switch of the mock is left out and its
 * capability line sits under the title. */
static void page_stocks(lv_obj_t *pane)
{
    static const char *const names[] = {"1 min", "5 min", "15 min"};
    static const int32_t values[] = {1, 5, 15};

    title(pane, "Stocks");
    toggle_row(pane, "Pre-market and after-hours", "st.ext", true);
    seg_row(pane, "Refresh", "st.refresh", names, values, 3, true);
}

/* Flights: how the numbers are written and how far from home planes are listed (docs/mockups/settings.html). The
 * radius is a step, so changing the units keeps the step and only the labels and the circle's size follow. */
static void page_flights(lv_obj_t *pane)
{
    static const char *const unit_names[] = {"Aviation", "Metric"};
    static const int32_t unit_values[] = {FLIGHT_UNITS_AVIATION, FLIGHT_UNITS_METRIC};
    static const char *const nm_names[] = {"25 nm", "50 nm", "100 nm"};
    static const char *const km_names[] = {"50 km", "100 km", "200 km"};
    static const int32_t radius_values[] = {0, 1, 2};

    int units = sp.settings->v.fl_units, step = sp.settings->v.fl_radius;
    int nm = flights_radius_nm(step, units);
    char radius[16], other[16], line[96];

    title(pane, "Flights");
    seg_row(pane, "Units", "fl.units", unit_names, unit_values, 2, false);
    note(pane, units == FLIGHT_UNITS_METRIC ? "Metres, kilometres per hour and kilometres."
                                            : "Feet, knots and nautical miles, as pilots use them.");
    seg_row(pane, "Radius", "fl.radius", units == FLIGHT_UNITS_METRIC ? km_names : nm_names, radius_values, 3, false);
    flights_fmt_radius(radius, sizeof radius, nm, units);
    if (units == FLIGHT_UNITS_METRIC) {
        snprintf(other, sizeof other, "%d nm", nm);                            /* 100 km is about 54 nm */
    } else {
        snprintf(other, sizeof other, "%ld km", lround(nm * 1.852));           /* 50 nm is about 93 km */
    }
    snprintf(line, sizeof line, "Planes within %s of home (about %s).", radius, other);
    note(pane, line);
}

/* The System page's two choices; the same ones the page's edit mode will offer (docs/mockups/system.html). */
static void page_pages(lv_obj_t *pane)
{
    static const char *const view_names[] = {"Columns", "Trends"};
    static const int32_t values[] = {0, 1};

    title(pane, "Pages");
    seg_row(pane, "System page", "sys.view", view_names, values, 2, true);
}

static void page_about(lv_obj_t *pane)
{
    title(pane, "About");
    value_row(pane, "Web page", "dashboard.local");
    value_row(pane, "IP address", "-");
    value_row(pane, "Firmware", DASH_VERSION);
    value_row(pane, "SD card", "-");
    value_row(pane, "Weather data", "Open-Meteo.com, CC BY 4.0");
}

/* Categories whose controls need parts that do not exist yet (pages, assets, and Wi-Fi without a radio). */
static void page_empty(lv_obj_t *pane, cat_t c)
{
    title(pane, CATS[c].name);
    lv_obj_t *l = text(pane, FONT_LABEL, COL_DIM, "Nothing to set here yet.");
    lv_obj_set_style_pad_top(l, 8, 0);
}

static void build_pane(void)
{
    sp.bright_slider = sp.bright_pct = NULL;
    lv_obj_clean(sp.pane);
    if (sp.cat != CAT_WIFI) {
        wifi_page_leave();
    }
    if (sp.cat != CAT_PC) {
        pair_page_leave();
    }
    if (sp.cat != CAT_PRINTER) {
        printer_setup_page_leave();
    }
    switch (sp.cat) {
    case CAT_WIFI:
        if (wifi_page_ready()) {
            wifi_page_build(sp.pane);
        } else {
            page_empty(sp.pane, sp.cat);
        }
        break;
    case CAT_DISPLAY: page_display(sp.pane); break;
    case CAT_TIME:    page_time(sp.pane); break;
    case CAT_UNITS:   page_units(sp.pane); break;
    case CAT_HOME:    page_home(sp.pane); break;
    case CAT_STOCKS:  page_stocks(sp.pane); break;
    case CAT_FLIGHTS: page_flights(sp.pane); break;
    case CAT_PAGES:   page_pages(sp.pane); break;
    case CAT_PRINTER:
        if (printer_setup_page_ready()) {
            printer_setup_page_build(sp.pane);
        } else {
            page_empty(sp.pane, sp.cat);
        }
        break;
    case CAT_PC:
        if (pair_page_ready()) {
            pair_page_build(sp.pane);
        } else {
            page_empty(sp.pane, sp.cat);
        }
        break;
    case CAT_ABOUT:  page_about(sp.pane); break;
    default:          page_empty(sp.pane, sp.cat); break;
    }
}

static void rebuild_cb(void *unused)
{
    (void)unused;
    sp.rebuild_pending = false;
    build_pane();
    picker_refresh();
}

/* Deleting the control that is handling a tap is not safe, so changes rebuild the pane afterwards. */
static void request_rebuild(void)
{
    if (!sp.rebuild_pending) {
        sp.rebuild_pending = true;
        lv_async_call(rebuild_cb, NULL);
    }
}

static void on_setting(const char *key, void *user)
{
    (void)user;
    if (!strcmp(key, "disp.bright")) {
        /* The slider may be mid-drag, so it is updated in place and never rebuilt. */
        if (sp.bright_slider) {
            lv_slider_set_value(sp.bright_slider, sp.settings->v.brightness, LV_ANIM_OFF);
            lv_label_set_text_fmt(sp.bright_pct, "%d%%", (int)sp.settings->v.brightness);
        }
        return;
    }
    request_rebuild();
}

/* ---- category list ---- */

static void paint_list(void)
{
    for (int i = 0; i < CAT_COUNT; i++) {
        bool on = i == sp.cat;
        lv_obj_set_style_image_recolor(sp.cat_icon[i], on ? COL_COOL : COL_DIM, 0);
        lv_obj_set_style_text_color(sp.cat_text[i], on ? COL_TEXT : COL_DIM, 0);
        lv_obj_set_hidden(sp.cat_bar[i], !on);
    }
}

void settings_page_select(int c)
{
    if (c < 0 || c >= CAT_COUNT) {
        return;
    }
    sp.cat = (cat_t)c;
    paint_list();
    build_pane();
    lv_obj_scroll_to_view(sp.cat_row[c], LV_ANIM_OFF);
}

static void cat_clicked(lv_event_t *e)
{
    settings_page_select((int)(intptr_t)lv_event_get_user_data(e));
}

static void build_list(void)
{
    sp.list = box(sp.root, LIST_W, LIST_H);
    lv_obj_set_pos(sp.list, LIST_X, LIST_Y);
    lv_obj_set_scrollable(sp.list, true);
    lv_obj_set_scroll_dir(sp.list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(sp.list, LV_SCROLLBAR_MODE_ON);
    lv_obj_set_clickable(sp.list, true);
    lv_obj_set_style_bg_color(sp.list, COL_TEXT, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(sp.list, LV_OPA_40, LV_PART_SCROLLBAR);
    lv_obj_set_style_width(sp.list, 5, LV_PART_SCROLLBAR);
    lv_obj_set_style_radius(sp.list, 3, LV_PART_SCROLLBAR);
    lv_obj_set_flex_flow(sp.list, LV_FLEX_FLOW_COLUMN);

    for (int i = 0; i < CAT_COUNT; i++) {
        lv_obj_t *r = box(sp.list, LIST_W - 12, LIST_ROW_H);
        lv_obj_set_clickable(r, true);
        lv_obj_add_event_cb(r, cat_clicked, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        sp.cat_row[i] = r;
        sp.cat_icon[i] = icon(r, CATS[i].icon, 24, COL_DIM);
        lv_obj_align(sp.cat_icon[i], LV_ALIGN_LEFT_MID, 14, 0);
        sp.cat_text[i] = text(r, FONT_TEXT, COL_DIM, CATS[i].name);
        lv_obj_align(sp.cat_text[i], LV_ALIGN_LEFT_MID, 54, 0);
        sp.cat_bar[i] = box(r, 3, 28);
        lv_obj_align(sp.cat_bar[i], LV_ALIGN_LEFT_MID, 0, 0);
        lv_obj_set_style_radius(sp.cat_bar[i], 2, 0);
        lv_obj_set_style_bg_color(sp.cat_bar[i], COL_COOL, 0);
        lv_obj_set_style_bg_opa(sp.cat_bar[i], LV_OPA_COVER, 0);
    }
}

/* The city search and the Wi-Fi password screen cover the whole area, so the list and the pane step aside while
 * one is open. */
static void city_visibility(bool open)
{
    lv_obj_set_hidden(sp.list, open);
    lv_obj_set_hidden(sp.pane, open);
}

/* ---- public ---- */

lv_obj_t *settings_page_build(lv_obj_t *parent, settings_t *settings)
{
    sp.settings = settings;
    /* Full screen, so the background runs up behind the top bar like the other pages; the content
     * starts below the bar. The mockup's night background: linear-gradient(160deg, a 0%, b 58%, c 100%),
     * drawn straight down as the weather page does. */
    sp.root = box(parent, LAYOUT_SCREEN_W, LAYOUT_SCREEN_H);
    lv_obj_set_pos(sp.root, 0, 0);
    lv_obj_set_style_pad_top(sp.root, LAYOUT_BAR_H, 0);
    static lv_grad_dsc_t grad;
    static const lv_color_t stops[3] = {LV_COLOR_MAKE(0x0D, 0x10, 0x20), LV_COLOR_MAKE(0x15, 0x19, 0x34),
                                        LV_COLOR_MAKE(0x1E, 0x1B, 0x3D)};
    static const lv_opa_t opas[3] = {LV_OPA_COVER, LV_OPA_COVER, LV_OPA_COVER};
    static const uint8_t fracs[3] = {0, 148, 255};
    lv_grad_init_stops(&grad, stops, opas, fracs, 3);
    lv_grad_vertical_init(&grad);
    lv_obj_set_style_bg_grad(sp.root, &grad, 0);
    lv_obj_set_style_bg_opa(sp.root, LV_OPA_COVER, 0);
    lv_obj_set_clickable(sp.root, true);

    build_list();

    sp.pane = box(sp.root, PANE_W, PANE_H);
    lv_obj_set_pos(sp.pane, PANE_X, LIST_Y);
    lv_obj_set_flex_flow(sp.pane, LV_FLEX_FLOW_COLUMN);
    /* A category with more rows than fit (Time & place with a manual clock) scrolls with a swipe. */
    lv_obj_set_scrollable(sp.pane, true);
    lv_obj_set_scroll_dir(sp.pane, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(sp.pane, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_bg_color(sp.pane, COL_TEXT, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(sp.pane, LV_OPA_40, LV_PART_SCROLLBAR);
    lv_obj_set_style_width(sp.pane, 5, LV_PART_SCROLLBAR);
    lv_obj_set_style_radius(sp.pane, 3, LV_PART_SCROLLBAR);

    build_picker();
    build_settime();
    city_screen_build(sp.root, settings, city_visibility);
    wifi_screen_build(sp.root, nullptr, city_visibility);
    settings_subscribe(settings, on_setting, NULL);
    settings_page_select(CAT_DISPLAY);
    return sp.root;
}

void settings_page_open_picker(const char *key)
{
    int32_t v;
    if (settings_get(sp.settings, key, &v)) {
        sp.pick_key = key;
        lv_label_set_text(sp.pick_title, key);
        picker_refresh();
        picker_show(true);
    }
}

void settings_page_set_manual_clock(manual_clock_t *clock)
{
    sp.clock = clock;
    if (sp.cat == CAT_TIME && sp.pane != nullptr) {
        request_rebuild();
    }
}

void settings_page_open_set_time(void)
{
    if (sp.clock) {
        settings_page_select(CAT_TIME);
        settime_open(NULL);
    }
}

void settings_page_set_search(city_search_t *search)
{
    sp.search = search;
    if (sp.cat == CAT_TIME && sp.pane != nullptr) {
        request_rebuild();
    }
}

void settings_page_open_city(const char *typed)
{
    if (sp.search) {
        settings_page_select(CAT_TIME);
        city_screen_open_with(sp.search, typed);
    }
}

void settings_page_set_wifi(wifi_t *wifi)
{
    wifi_page_set_wifi(wifi);
    if (sp.cat == CAT_WIFI && sp.pane != nullptr) {
        request_rebuild();
    }
}

void settings_page_set_pairing(pairing_t *pairing, const pclink_t *link)
{
    pair_page_set(pairing, link);
    if (sp.cat == CAT_PC && sp.pane != nullptr) {
        request_rebuild();
    }
}

void settings_page_set_printer_setup(printer_setup_t *setup, const char *url)
{
    printer_setup_page_set(setup, url);
    if (sp.cat == CAT_PRINTER && sp.pane != nullptr) {
        request_rebuild();
    }
}

void settings_page_set_printer_link(const store_t *store, printer_link_t *link)
{
    printer_setup_page_set_link(store, link);
    if (sp.cat == CAT_PRINTER && sp.pane != nullptr) {
        request_rebuild();
    }
}

void settings_page_open_wifi(const char *ssid)
{
    if (wifi_page_ready()) {
        settings_page_select(CAT_WIFI);
        if (ssid != nullptr && ssid[0] != '\0') {
            wifi_screen_open(ssid);
        } else {
            wifi_screen_open_other();
        }
    }
}

void settings_page_open(void)
{
    city_screen_close();
    wifi_screen_close();
    sp.pick_key = NULL;
    picker_show(false);
    settime_show(false);
    settings_page_select(CAT_WIFI);
    lv_obj_scroll_to_y(sp.list, 0, LV_ANIM_OFF);
}
