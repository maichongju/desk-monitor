#include "pair_page.h"

#include <stdio.h>
#include <string.h>

#include "layout.h"
#include "theme.h"

#define PANE_W   876
#define PANE_H   LAYOUT_CONTENT_H
#define TITLE_H  50
#define ROW_H    80
#define BTN_H    46
#define POLL_MS  200

static struct {
    pairing_t       *pairing;
    const pclink_t  *link;
    lv_obj_t        *pane;
    lv_timer_t      *timer;
    uint32_t         drawn_rev, drawn_secs;
    bool             drawn_conn;
    bool             showing;
} pp;

/* ---- small builders (the same look as the other Settings categories) ---- */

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

static lv_obj_t *row_flex(lv_obj_t *parent, int w, int h, int gap)
{
    lv_obj_t *r = box(parent, w, h);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(r, gap, 0);
    return r;
}

static lv_obj_t *button(lv_obj_t *parent, const char *label, lv_color_t color, lv_color_t border, lv_event_cb_t cb)
{
    lv_obj_t *b = row_flex(parent, LV_SIZE_CONTENT, BTN_H, 10);
    lv_obj_set_flex_align(b, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_hor(b, 22, 0);
    lv_obj_set_style_radius(b, 10, 0);
    lv_obj_set_style_border_width(b, 1, 0);
    lv_obj_set_style_border_color(b, border, 0);
    lv_obj_set_style_border_opa(b, LV_OPA_COVER, 0);
    (void)text(b, FONT_TEXT, color, label);
    lv_obj_set_clickable(b, true);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
    return b;
}

static lv_obj_t *note(lv_obj_t *parent, const char *s)
{
    lv_obj_t *l = text(parent, FONT_LABEL, COL_DIM, s);
    lv_obj_set_width(l, PANE_W);
    lv_obj_set_style_pad_top(l, 12, 0);
    return l;
}

/* ---- actions: they only change the pairing; the timer redraws ---- */

static void open_clicked(lv_event_t *e)
{
    (void)e;
    (void)pairing_open(pp.pairing);
}

static void cancel_clicked(lv_event_t *e)
{
    (void)e;
    pairing_close(pp.pairing);
}

static void forget_clicked(lv_event_t *e)
{
    (void)e;
    pairing_forget(pp.pairing);
}

/* ---- drawing ---- */

static void title(lv_obj_t *pane)
{
    lv_obj_t *t = box(pane, PANE_W, TITLE_H);
    lv_obj_align(text(t, FONT_TEXT, COL_DIM, "PC"), LV_ALIGN_LEFT_MID, 0, 0);
}

/* The code, in two groups of three, with the time left and a way out. */
static void draw_code(lv_obj_t *pane, uint32_t secs)
{
    const char *code = pairing_code(pp.pairing);
    char        a[4] = {code[0], code[1], code[2], '\0'};
    char        b[4] = {code[3], code[4], code[5], '\0'};
    lv_obj_t   *digits = row_flex(pane, PANE_W, 90, 28);
    lv_obj_set_flex_align(digits, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    (void)text(digits, FONT_DRUM, COL_TEXT, a);
    (void)text(digits, FONT_DRUM, COL_TEXT, b);

    char left[40];
    snprintf(left, sizeof left, "Valid for %u:%02u", (unsigned)(secs / 60), (unsigned)(secs % 60));
    lv_obj_t *t = text(pane, FONT_TEXT, COL_DIM, left);
    lv_obj_set_width(t, PANE_W);
    lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);

    lv_obj_t *n = note(pane, "Type this code into the PC agent: pc-agent pair");
    lv_obj_set_style_text_align(n, LV_TEXT_ALIGN_CENTER, 0);

    lv_obj_t *btn = row_flex(pane, PANE_W, BTN_H + 24, 0);
    lv_obj_set_flex_align(btn, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER);
    (void)button(btn, "Cancel", COL_TEXT, COL_LINE, cancel_clicked);
}

/* The paired PC: its name, whether it is linked now, and Forget. */
static void draw_paired(lv_obj_t *pane, bool connected)
{
    lv_obj_t *r = row_flex(pane, PANE_W, ROW_H, 16);
    (void)icon(r, ICON_PC, 24, connected ? COL_OK : COL_DIM);

    lv_obj_t *col = box(r, 0, LV_SIZE_CONTENT);
    lv_obj_set_flex_grow(col, 1);
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(col, 2, 0);
    lv_obj_t *name = text(col, FONT_TEXT, COL_TEXT, pairing_pc(pp.pairing)[0] ? pairing_pc(pp.pairing) : "PC");
    lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
    lv_obj_set_width(name, lv_pct(100));
    (void)text(col, FONT_LABEL, connected ? COL_OK : COL_DIM, connected ? "Connected" : "Paired, not connected");

    (void)button(r, "Forget", COL_HOT, lv_color_mix(COL_HOT, COL_BG, 140), forget_clicked);

    lv_obj_t *again = row_flex(pane, PANE_W, BTN_H + 24, 0);
    lv_obj_set_flex_align(again, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER);
    (void)button(again, "Pair another PC", COL_COOL, COL_COOL, open_clicked);
    (void)note(pane, "Pairing another PC replaces this one.");
}

static void draw_unpaired(lv_obj_t *pane)
{
    lv_obj_t *r = row_flex(pane, PANE_W, ROW_H, 16);
    (void)icon(r, ICON_PC, 24, COL_DIM);
    lv_obj_t *name = text(r, FONT_TEXT, COL_TEXT, "No PC is paired");
    lv_obj_set_flex_grow(name, 1);
    (void)button(r, "Pair a PC", COL_COOL, COL_COOL, open_clicked);
    (void)note(pane, "Shows a code to type into the PC agent.");
}

static void draw(void)
{
    lv_obj_t *pane = pp.pane;
    title(pane);
    uint32_t secs = pairing_seconds_left(pp.pairing);   /* also closes an expired window */
    bool     connected = pp.link != nullptr && pclink_full_access(pp.link);
    if (pairing_is_open(pp.pairing)) {
        draw_code(pane, secs);
    } else if (pairing_paired(pp.pairing)) {
        draw_paired(pane, connected);
    } else {
        draw_unpaired(pane);
    }
    pp.drawn_rev = pp.pairing->revision;
    pp.drawn_secs = secs;
    pp.drawn_conn = connected;
}

static void timer_cb(lv_timer_t *t)
{
    (void)t;
    if (!pp.showing) {
        return;
    }
    uint32_t secs = pairing_seconds_left(pp.pairing);
    bool     connected = pp.link != nullptr && pclink_full_access(pp.link);
    if (pp.pairing->revision == pp.drawn_rev && secs == pp.drawn_secs && connected == pp.drawn_conn) {
        return;
    }
    lv_obj_clean(pp.pane);
    draw();
}

/* ---- public ---- */

void pair_page_set(pairing_t *pairing, const pclink_t *link)
{
    pp.pairing = pairing;
    pp.link = link;
}

bool pair_page_ready(void)
{
    return pp.pairing != nullptr;
}

void pair_page_build(lv_obj_t *pane)
{
    if (pp.pairing == nullptr) {
        return;
    }
    if (pp.timer == nullptr) {
        pp.timer = lv_timer_create(timer_cb, POLL_MS, NULL);
    }
    pp.pane = pane;
    pp.showing = true;
    draw();
    lv_timer_resume(pp.timer);
}

void pair_page_leave(void)
{
    pp.showing = false;
    if (pp.timer != nullptr) {
        lv_timer_pause(pp.timer);
    }
}
