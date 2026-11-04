#include "wifi_page.h"

#include <stdio.h>
#include <string.h>

#include "theme.h"
#include "layout.h"
#include "wifi_screen.h"

/* Geometry for the 876 x 392 pane (docs/mockups/settings.html, .atr .wc .wn). */
#define PANE_W     876
#define PANE_H     LAYOUT_CONTENT_H
#define HEAD_H     56
#define CUR_H      80
#define NOTE_H     40
#define LABEL_H    34
#define ROW_H      62
#define BTN_H      46
#define SCROLL_PAD 18     /* room for the scrollbar */
#define ROW_W      (PANE_W - SCROLL_PAD)
#define POLL_MS    150

#define COL_BAR_ON  COL_DIM
#define COL_BAR_OFF COL_FAINT

static struct {
    wifi_t     *wifi;
    lv_obj_t   *pane, *list;
    lv_timer_t *timer;
    uint32_t    drawn;
    int32_t     scroll_y;
    bool        showing;
} wp;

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

static lv_obj_t *row_flex(lv_obj_t *parent, int w, int h, int gap)
{
    lv_obj_t *r = box(parent, w, h);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(r, gap, 0);
    return r;
}

/* Signal strength: four bars of rising height in a 24 px square, `n` of them lit. */
static void signal_bars(lv_obj_t *parent, int n)
{
    static const int h[4] = {6, 10, 14, 18};
    lv_obj_t *s = box(parent, 24, 24);
    for (int i = 0; i < 4; i++) {
        lv_obj_t *b = box(s, 3, h[i]);
        lv_obj_set_pos(b, 3 + i * 11 / 2, 21 - h[i]);
        lv_obj_set_style_radius(b, 1, 0);
        lv_obj_set_style_bg_color(b, i < n ? COL_BAR_ON : COL_BAR_OFF, 0);
        lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    }
}

/* A bordered button: optional icon, then the word. */
static lv_obj_t *button(lv_obj_t *parent, const char *label, bool has_icon, icon_t id, lv_color_t color,
                        lv_color_t border, lv_event_cb_t cb)
{
    lv_obj_t *b = row_flex(parent, LV_SIZE_CONTENT, BTN_H, 10);
    lv_obj_set_flex_align(b, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_hor(b, 18, 0);
    lv_obj_set_style_radius(b, 10, 0);
    lv_obj_set_style_border_width(b, 1, 0);
    lv_obj_set_style_border_color(b, border, 0);
    lv_obj_set_style_border_opa(b, LV_OPA_COVER, 0);
    if (has_icon) {
        (void)icon(b, id, 24, color);
    }
    (void)text(b, FONT_TEXT, color, label);
    if (cb != nullptr) {
        lv_obj_set_clickable(b, true);
        lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
    }
    return b;
}

/* ---- actions ---- */

static void scan_clicked(lv_event_t *e)
{
    (void)e;
    (void)wifi_scan(wp.wifi);
}

static void disconnect_clicked(lv_event_t *e)
{
    (void)e;
    wifi_disconnect(wp.wifi);
}

static void forget_clicked(lv_event_t *e)
{
    (void)e;
    wifi_forget(wp.wifi);
}

static void other_clicked(lv_event_t *e)
{
    (void)e;
    wifi_screen_open_other();
}

/* A saved network, or an open one, joins at once; the rest ask for the password. */
static void network_clicked(lv_event_t *e)
{
    size_t i = (size_t)(uintptr_t)lv_event_get_user_data(e);
    if (i >= wp.wifi->count) {
        return;
    }
    const hal_wifi_ap_t *ap = &wp.wifi->nearby[i];
    if (wifi_join_saved(wp.wifi, ap->ssid)) {
        return;
    }
    if (!ap->secured) {
        (void)wifi_join(wp.wifi, ap->ssid, nullptr);
    } else {
        wifi_screen_open(ap->ssid);
    }
}

/* ---- drawing ---- */

static void draw_head(lv_obj_t *pane)
{
    lv_obj_t *r = box(pane, PANE_W, HEAD_H);
    lv_obj_align(text(r, FONT_TEXT, COL_DIM, "Wi-Fi"), LV_ALIGN_LEFT_MID, 0, 0);
    bool busy = wp.wifi->scanning;
    lv_obj_t *b = button(r, busy ? "Scanning..." : "Scan", true, ICON_RELOAD, COL_COOL, COL_COOL,
                         busy ? nullptr : scan_clicked);
    lv_obj_align(b, LV_ALIGN_RIGHT_MID, 0, 0);
    if (busy) {
        lv_obj_set_style_opa(b, LV_OPA_50, 0);
    }
}

/* The network the device is on, or is joining: name on top, then bars, band and address underneath. */
static void draw_current(lv_obj_t *pane)
{
    const hal_wifi_status_t *st = &wp.wifi->st;
    bool up = st->state == HAL_WIFI_CONNECTED;
    lv_obj_t *r = row_flex(pane, PANE_W, CUR_H, 16);
    line_below(r);
    (void)icon(r, ICON_WIFI, 24, up ? COL_OK : COL_DIM);

    lv_obj_t *col = box(r, 0, LV_SIZE_CONTENT);
    lv_obj_set_flex_grow(col, 1);
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(col, 2, 0);
    lv_obj_t *name = text(col, FONT_TEXT, COL_TEXT, st->ssid);
    lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
    lv_obj_set_width(name, lv_pct(100));
    if (up) {
        lv_obj_t *sub = row_flex(col, LV_SIZE_CONTENT, 24, 8);
        signal_bars(sub, wifi_bars(st->rssi));
        char buf[40];
        snprintf(buf, sizeof buf, "%s  -  %s", wifi_band(st->channel), st->ip);
        (void)text(sub, FONT_LABEL, COL_DIM, buf);
        lv_obj_t *btns = row_flex(r, LV_SIZE_CONTENT, BTN_H, 10);
        (void)button(btns, "Disconnect", false, ICON_WIFI, COL_TEXT, COL_LINE, disconnect_clicked);
        (void)button(btns, "Forget", false, ICON_WIFI, COL_HOT, lv_color_mix(COL_HOT, COL_BG, 140), forget_clicked);
    } else {
        (void)text(col, FONT_LABEL, COL_DIM, "Connecting...");
    }
}

/* What the last join said, when it was refused. */
static void draw_failure(lv_obj_t *pane)
{
    const hal_wifi_status_t *st = &wp.wifi->st;
    char buf[HAL_WIFI_SSID_MAX + 40];
    snprintf(buf, sizeof buf, "%s: %s", st->ssid,
             st->state == HAL_WIFI_FAILED_AUTH ? "wrong password" : "network not found");
    lv_obj_t *r = row_flex(pane, PANE_W, NOTE_H, 10);
    (void)icon(r, ICON_INFO, 20, COL_HOT);
    lv_obj_t *l = text(r, FONT_LABEL, COL_HOT, buf);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_width(l, PANE_W - 40);
}

static void draw_network(lv_obj_t *list, size_t i)
{
    const hal_wifi_ap_t *ap = &wp.wifi->nearby[i];
    lv_obj_t *r = row_flex(list, ROW_W, ROW_H, 14);
    line_below(r);
    lv_obj_set_clickable(r, true);
    lv_obj_add_event_cb(r, network_clicked, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
    lv_obj_t *name = text(r, FONT_TEXT, COL_TEXT, ap->ssid);
    lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
    lv_obj_set_flex_grow(name, 1);
    (void)text(r, FONT_LABEL, COL_DIM, wifi_band(ap->channel));
    lv_obj_t *lock = box(r, 20, 20);   /* an open network leaves the slot empty so the bars line up */
    if (ap->secured) {
        lv_obj_center(icon(lock, ICON_LOCK, 20, COL_DIM));
    }
    signal_bars(r, wifi_bars(ap->rssi));
}

static void draw(void)
{
    lv_obj_t *pane = wp.pane;
    const wifi_t *w = wp.wifi;
    draw_head(pane);

    bool current = w->st.state == HAL_WIFI_CONNECTED || w->st.state == HAL_WIFI_CONNECTING;
    bool failed = w->st.state == HAL_WIFI_FAILED_AUTH || w->st.state == HAL_WIFI_FAILED_NOT_FOUND;
    int used = HEAD_H + LABEL_H;
    if (current) {
        draw_current(pane);
        used += CUR_H;
    } else if (failed) {
        draw_failure(pane);
        used += NOTE_H;
    }

    lv_obj_t *label = text(pane, FONT_LABEL, COL_DIM, "Nearby");
    lv_obj_set_height(label, LABEL_H);
    lv_obj_set_style_pad_top(label, 8, 0);

    wp.list = box(pane, PANE_W, PANE_H - used);
    lv_obj_set_scrollable(wp.list, true);
    lv_obj_set_scroll_dir(wp.list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(wp.list, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_clickable(wp.list, true);
    lv_obj_set_style_bg_color(wp.list, COL_TEXT, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(wp.list, LV_OPA_40, LV_PART_SCROLLBAR);
    lv_obj_set_style_width(wp.list, 5, LV_PART_SCROLLBAR);
    lv_obj_set_style_radius(wp.list, 3, LV_PART_SCROLLBAR);
    lv_obj_set_flex_flow(wp.list, LV_FLEX_FLOW_COLUMN);

    /* Rows are drawn in order; the network already on top is left out. A scan in progress fades the old list. */
    for (size_t i = 0; i < w->count; i++) {
        if (current && strcmp(w->nearby[i].ssid, w->st.ssid) == 0) {
            continue;
        }
        draw_network(wp.list, i);
    }
    if (w->count == 0 && w->scanned && !w->scanning) {
        lv_obj_t *none = text(wp.list, FONT_LABEL, COL_DIM, "No networks found.");
        lv_obj_set_style_pad_top(none, 12, 0);
        lv_obj_set_style_pad_bottom(none, 12, 0);
    }
    if (w->scanning) {
        lv_obj_set_style_opa(wp.list, LV_OPA_40, 0);
    }

    /* "Join other" stays at full strength under the faded list. */
    lv_obj_t *other = row_flex(wp.list, ROW_W, ROW_H, 14);
    lv_obj_set_clickable(other, true);
    lv_obj_add_event_cb(other, other_clicked, LV_EVENT_CLICKED, NULL);
    (void)icon(other, ICON_PLUS, 24, COL_COOL);
    (void)text(other, FONT_TEXT, COL_COOL, "Join other");
    wp.drawn = wifi_revision(w);
}

/* Redraws after a change, keeping the list where the user scrolled it. */
static void timer_cb(lv_timer_t *t)
{
    (void)t;
    if (!wp.showing || wifi_revision(wp.wifi) == wp.drawn) {
        return;
    }
    wp.scroll_y = lv_obj_get_scroll_y(wp.list);
    lv_obj_clean(wp.pane);
    draw();
    lv_obj_update_layout(wp.list);
    lv_obj_scroll_to_y(wp.list, wp.scroll_y, LV_ANIM_OFF);
}

/* ---- public ---- */

void wifi_page_set_wifi(wifi_t *wifi)
{
    wp.wifi = wifi;
    wifi_screen_set_wifi(wifi);
}

bool wifi_page_ready(void)
{
    return wp.wifi != nullptr;
}

void wifi_page_build(lv_obj_t *pane)
{
    if (wp.wifi == nullptr) {
        return;
    }
    if (wp.timer == nullptr) {
        wp.timer = lv_timer_create(timer_cb, POLL_MS, NULL);
    }
    wp.pane = pane;
    if (!wp.showing) {
        wp.showing = true;
        wp.scroll_y = 0;
        (void)wifi_scan(wp.wifi);   /* a fresh list each time the category is opened, not on each redraw */
    }
    draw();
    lv_timer_resume(wp.timer);
}

void wifi_page_leave(void)
{
    wp.showing = false;
    wp.list = nullptr;
    if (wp.timer != nullptr) {
        lv_timer_pause(wp.timer);
    }
}
