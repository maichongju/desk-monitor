#include "city_screen.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "keyboard.h"
#include "theme.h"
#include "layout.h"

/* Geometry from the mockup (docs/mockups/settings.html, .kf .mt .kb), moved up by the 40 px top bar the
 * content starts below: the field, the line for matches or a message, then four rows of keys. */
#define AREA_H     412
#define BACK_W     56
#define FIELD_Y    8
#define FIELD_H    64
#define MSG_Y      74
#define MSG_H      40
#define KB_Y       118
#define CHIP_SUB_MAX 330

static const char HINT[] = "Type a city, then tap the check.";

static struct {
    settings_t              *settings;
    city_search_t           *search;
    city_screen_visibility_t on_visibility;
    lv_obj_t                *root, *kb, *field_text, *field_hint, *caret, *msg, *chips;
    lv_obj_t                *chip[GEOCODE_MAX_RESULTS], *chip_name[GEOCODE_MAX_RESULTS], *chip_sub[GEOCODE_MAX_RESULTS];
    lv_timer_t              *poll;
    keyboard_t               board;
    char                     text[GEOCODE_QUERY_MAX + 1];
    size_t                   len;
    bool                     open, busy;
    place_info_t             results[GEOCODE_MAX_RESULTS];
    size_t                   count;
} cs;

/* ---- small builders (the page's own are private to it) ---- */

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

/* ---- state shown on screen ---- */

static void show_message(const char *s, lv_color_t color)
{
    lv_obj_set_hidden(cs.chips, true);
    lv_label_set_text(cs.msg, s);
    lv_obj_set_style_text_color(cs.msg, color, 0);
    lv_obj_set_hidden(cs.msg, false);
}

static void clear_results(void)
{
    cs.count = 0;
    show_message(HINT, COL_DIM);
}

/* "Ontario, Canada": what follows the name on a chip, with no repeat of the name. */
static void sub_label(const place_info_t *p, char *buf, size_t cap)
{
    place_info_t rest = *p;
    rest.place.name[0] = '\0';
    if (strcmp(rest.region, p->place.name) == 0) {
        rest.region[0] = '\0';
    }
    (void)place_label(&rest, buf, cap);
}

static void show_results(void)
{
    lv_obj_set_hidden(cs.msg, true);
    for (size_t i = 0; i < GEOCODE_MAX_RESULTS; i++) {
        bool on = i < cs.count;
        lv_obj_set_hidden(cs.chip[i], !on);
        if (!on) {
            continue;
        }
        char sub[PLACE_NAME_MAX * 2 + 4];
        sub_label(&cs.results[i], sub, sizeof sub);
        lv_label_set_text(cs.chip_name[i], cs.results[i].place.name);
        lv_label_set_text(cs.chip_sub[i], sub);
        lv_obj_set_hidden(cs.chip_sub[i], sub[0] == '\0');
        lv_obj_set_style_border_color(cs.chip[i], i == 0 ? COL_COOL : COL_LINE, 0);   /* the first match is outlined */
    }
    lv_obj_set_hidden(cs.chips, false);
}

static void show_text(void)
{
    lv_label_set_text(cs.field_text, cs.text);
    lv_obj_set_hidden(cs.field_hint, cs.len > 0);
}

/* After typing or deleting: a capital starts the text and every word, as in "New York". */
static void autoshift(void)
{
    keyboard_set_shift(&cs.board, cs.len == 0 || cs.text[cs.len - 1] == ' ' || cs.text[cs.len - 1] == '-');
}

static void set_busy(bool busy)
{
    cs.busy = busy;
    keyboard_set_busy(&cs.board, busy);
}

/* ---- keys ---- */

static void type_char(char c)
{
    if (cs.len >= GEOCODE_QUERY_MAX || (c == ' ' && (cs.len == 0 || cs.text[cs.len - 1] == ' '))) {
        return;
    }
    cs.text[cs.len++] = c;
    cs.text[cs.len] = '\0';
}

static void start_search(void)
{
    if (cs.len == 0 || !city_search_start(cs.search, cs.text)) {
        return;
    }
    set_busy(true);
    show_message("Searching...", COL_DIM);
}

static void on_char(char c, void *user)
{
    (void)user;
    type_char(c);
    show_text();
    clear_results();
    autoshift();
}

static void on_back(void *user)
{
    (void)user;
    if (cs.len > 0) {
        cs.text[--cs.len] = '\0';
        show_text();
        clear_results();
        autoshift();
    }
}

static void on_go(void *user)
{
    (void)user;
    start_search();
}

static void build_keyboard(lv_obj_t *parent)
{
    keyboard_cfg_t cfg = {.key_font = FONT_TEXT, .small_font = FONT_LABEL, .text = COL_TEXT,
                          .dim = COL_DIM, .before_space = ',', .after_space = '.', .shift_labels = true,
                          .on_char = on_char, .on_back = on_back, .on_go = on_go};
    cs.kb = keyboard_build(&cs.board, parent, LAYOUT_MARGIN, KB_Y, &cfg);
}

/* ---- results and the poll ---- */

static void pick(lv_event_t *e)
{
    size_t i = (size_t)(uintptr_t)lv_event_get_user_data(e);
    if (i >= cs.count) {
        return;
    }
    place_info_t chosen = cs.results[i];
    city_screen_close();
    uint32_t now = lv_tick_get();
    settings_set_place(cs.settings, &chosen, now);
    settings_set(cs.settings, "loc.auto", 0, now);   /* picking by hand means Manual */
}

static void poll_cb(lv_timer_t *t)
{
    (void)t;
    place_info_t found[GEOCODE_MAX_RESULTS];
    size_t n;
    geocode_status_t st;
    if (!cs.open || !city_search_take(cs.search, found, GEOCODE_MAX_RESULTS, &n, &st)) {
        return;
    }
    set_busy(false);
    switch (st) {
    case GEOCODE_OK:
        memcpy(cs.results, found, n * sizeof found[0]);
        cs.count = n;
        show_results();
        break;
    case GEOCODE_NO_MATCH:
    case GEOCODE_BAD_QUERY:
        cs.count = 0;
        show_message("No place found. Check the spelling.", COL_DIM);
        break;
    case GEOCODE_NETWORK:
        cs.count = 0;
        show_message("No connection. Try again.", COL_WARN);
        break;
    default:
        cs.count = 0;
        show_message("The search did not work. Try again.", COL_WARN);
        break;
    }
}

/* ---- screen ---- */

static void back_clicked(lv_event_t *e)
{
    (void)e;
    city_screen_close();
}

static lv_obj_t *build_chip(lv_obj_t *parent, size_t i)
{
    lv_obj_t *c = box(parent, LV_SIZE_CONTENT, MSG_H);
    lv_obj_set_style_pad_hor(c, 16, 0);
    lv_obj_set_style_radius(c, 10, 0);
    lv_obj_set_style_border_width(c, 1, 0);
    lv_obj_set_style_border_opa(c, LV_OPA_COVER, 0);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(c, 10, 0);
    lv_obj_set_clickable(c, true);
    lv_obj_add_event_cb(c, pick, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
    cs.chip_name[i] = text(c, FONT_TEXT, COL_TEXT, "");
    cs.chip_sub[i] = text(c, FONT_LABEL, COL_DIM, "");
    lv_obj_set_style_max_width(cs.chip_sub[i], CHIP_SUB_MAX, 0);
    lv_label_set_long_mode(cs.chip_sub[i], LV_LABEL_LONG_DOT);
    return c;
}

void city_screen_build(lv_obj_t *parent, settings_t *settings, city_screen_visibility_t on_visibility)
{
    cs.settings = settings;
    cs.on_visibility = on_visibility;
    cs.root = box(parent, LAYOUT_SCREEN_W, AREA_H);
    lv_obj_set_pos(cs.root, 0, 0);
    lv_obj_set_clickable(cs.root, true);   /* swallows taps so nothing behind it reacts */

    /* Back arrow, then the field: pin, the typed text (or its hint), a caret, a line under it. */
    lv_obj_t *back = box(cs.root, BACK_W, FIELD_H);
    lv_obj_set_pos(back, LAYOUT_MARGIN - 12, FIELD_Y);
    lv_obj_set_clickable(back, true);
    lv_obj_add_event_cb(back, back_clicked, LV_EVENT_CLICKED, NULL);
    lv_obj_center(icon(back, ICON_BACK, 24, COL_DIM));

    int field_x = LAYOUT_MARGIN - 12 + BACK_W + 4;
    lv_obj_t *field = box(cs.root, KEYBOARD_WIDTH + LAYOUT_MARGIN - field_x, FIELD_H);
    lv_obj_set_pos(field, field_x, FIELD_Y);
    lv_obj_set_style_border_side(field, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_width(field, 2, 0);
    lv_obj_set_style_border_color(field, COL_COOL, 0);
    lv_obj_set_style_border_opa(field, LV_OPA_COVER, 0);
    lv_obj_set_flex_flow(field, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(field, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(field, 14, 0);
    (void)icon(field, ICON_PIN, 24, COL_DIM);
    cs.field_hint = text(field, FONT_TEXT, COL_FAINT, "City");
    cs.field_text = text(field, FONT_TEXT, COL_TEXT, "");
    cs.caret = box(field, 2, 30);
    lv_obj_set_style_bg_color(cs.caret, COL_COOL, 0);
    lv_obj_set_style_bg_opa(cs.caret, LV_OPA_COVER, 0);
    lv_obj_set_style_margin_left(cs.caret, -12, 0);   /* the text and its caret sit close together */

    /* The matches, or a short message in their place. */
    cs.msg = text(cs.root, FONT_LABEL, COL_DIM, HINT);
    lv_obj_set_pos(cs.msg, LAYOUT_MARGIN, MSG_Y + 8);
    cs.chips = box(cs.root, KEYBOARD_WIDTH, MSG_H);
    lv_obj_set_pos(cs.chips, LAYOUT_MARGIN, MSG_Y);
    lv_obj_set_flex_flow(cs.chips, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(cs.chips, 12, 0);
    for (size_t i = 0; i < GEOCODE_MAX_RESULTS; i++) {
        cs.chip[i] = build_chip(cs.chips, i);
    }
    lv_obj_set_hidden(cs.chips, true);

    build_keyboard(cs.root);
    cs.poll = lv_timer_create(poll_cb, 100, NULL);
    lv_timer_pause(cs.poll);
    lv_obj_set_hidden(cs.root, true);
}

static void reset(void)
{
    cs.text[0] = '\0';
    cs.len = 0;
    keyboard_reset(&cs.board);
    set_busy(false);
    show_text();
    clear_results();
    autoshift();
}

void city_screen_open(city_search_t *search)
{
    cs.search = search;
    city_search_discard(search);   /* a result left over from an earlier visit is not this one's */
    reset();
    cs.open = true;
    lv_timer_resume(cs.poll);
    lv_obj_set_hidden(cs.root, false);
    if (cs.on_visibility) {
        cs.on_visibility(true);
    }
}

void city_screen_open_with(city_search_t *search, const char *typed)
{
    city_screen_open(search);
    for (const char *p = typed; p != nullptr && *p != '\0'; p++) {
        type_char(*p);
    }
    show_text();
    autoshift();
    start_search();
}

void city_screen_close(void)
{
    if (!cs.open) {
        return;
    }
    cs.open = false;
    city_search_discard(cs.search);
    lv_timer_pause(cs.poll);
    lv_obj_set_hidden(cs.root, true);
    if (cs.on_visibility) {
        cs.on_visibility(false);
    }
}

bool city_screen_is_open(void)
{
    return cs.open;
}
