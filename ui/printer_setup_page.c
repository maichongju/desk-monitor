#include "printer_setup_page.h"

#include <stdio.h>
#include <string.h>

#include "layout.h"
#include "theme.h"

#define PANE_W   876
#define TITLE_H  50
#define ROW_H    80
#define BTN_H    46
#define QR_SIZE  220
#define POLL_MS  200

static struct {
    printer_setup_t *setup;
    char             url[96];
    lv_obj_t        *pane;
    lv_obj_t        *valid;   /* the "Valid for" line while the code is shown: the only part that changes each second */
    lv_timer_t      *timer;
    uint32_t         drawn_rev, drawn_secs;
    bool             showing;
} sp;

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

static lv_obj_t *note(lv_obj_t *parent, const char *s, int w)
{
    lv_obj_t *l = text(parent, FONT_LABEL, COL_DIM, s);
    lv_obj_set_width(l, w);
    lv_obj_set_style_pad_top(l, 12, 0);
    return l;
}

/* ---- actions: they only change the setup; the timer redraws ---- */

static void open_clicked(lv_event_t *e)
{
    (void)e;
    (void)printer_setup_open(sp.setup);
}

static void cancel_clicked(lv_event_t *e)
{
    (void)e;
    printer_setup_close(sp.setup);
}

static void forget_clicked(lv_event_t *e)
{
    (void)e;
    printer_setup_forget(sp.setup);
}

/* ---- drawing ---- */

/* Days since 1970-01-01 to a calendar date (Howard Hinnant's civil_from_days). */
static void civil_from_days(int64_t z, int *y, int *m, int *d)
{
    z += 719468;
    int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    int64_t doe = z - era * 146097;
    int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int64_t yy = yoe + era * 400;
    int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    int64_t mp = (5 * doy + 2) / 153;
    *d = (int)(doy - (153 * mp + 2) / 5 + 1);
    *m = (int)(mp < 10 ? mp + 3 : mp - 9);
    *y = (int)(yy + (*m <= 2));
}

static void title(lv_obj_t *pane)
{
    lv_obj_t *t = box(pane, PANE_W, TITLE_H);
    lv_obj_align(text(t, FONT_TEXT, COL_DIM, "Printer"), LV_ALIGN_LEFT_MID, 0, 0);
}

/* The QR code and its address on the left, the code, the time left and the way out on the right. */
static void draw_code(lv_obj_t *pane, uint32_t secs)
{
    lv_obj_t *row = row_flex(pane, PANE_W, QR_SIZE + 12, 40);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);

    lv_obj_t *left = box(row, QR_SIZE, QR_SIZE + 12);
    lv_obj_t *qr = lv_qrcode_create(left);
    lv_qrcode_set_size(qr, QR_SIZE);
    lv_qrcode_set_dark_color(qr, lv_color_hex(0x0E1116));
    lv_qrcode_set_light_color(qr, lv_color_hex(0xE6EAF0));
    (void)lv_qrcode_update(qr, sp.url, (uint32_t)strlen(sp.url));
    lv_obj_set_pos(qr, 0, 0);

    lv_obj_t *right = box(row, PANE_W - QR_SIZE - 40, QR_SIZE + 12);
    lv_obj_set_flex_flow(right, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(right, 6, 0);

    const char *code = printer_setup_code(sp.setup);
    char        a[4] = {code[0], code[1], code[2], '\0'};
    char        b[4] = {code[3], code[4], code[5], '\0'};
    lv_obj_t   *digits = row_flex(right, lv_pct(100), 70, 22);
    (void)text(digits, FONT_DRUM, COL_TEXT, a);
    (void)text(digits, FONT_DRUM, COL_TEXT, b);

    char left_text[40];
    snprintf(left_text, sizeof left_text, "Valid for %u:%02u", (unsigned)(secs / 60), (unsigned)(secs % 60));
    sp.valid = text(right, FONT_TEXT, COL_DIM, left_text);

    lv_obj_t *step = note(right, "Scan the code with your phone, or open this address on a PC on the same Wi-Fi, then enter the code above.", lv_pct(100));
    lv_obj_set_style_pad_top(step, 8, 0);
    lv_obj_t *url = text(right, FONT_LABEL, COL_COOL, sp.url);
    lv_label_set_long_mode(url, LV_LABEL_LONG_DOT);
    lv_obj_set_width(url, lv_pct(100));

    lv_obj_t *btn = row_flex(pane, PANE_W, BTN_H + 12, 0);
    lv_obj_set_flex_align(btn, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER);
    (void)button(btn, "Cancel", COL_TEXT, COL_LINE, cancel_clicked);
}

static void draw_set_up(lv_obj_t *pane)
{
    const printer_creds_t *c = &sp.setup->creds;
    lv_obj_t *r = row_flex(pane, PANE_W, ROW_H, 16);
    (void)icon(r, ICON_PRINTER, 24, COL_OK);

    lv_obj_t *col = box(r, 0, LV_SIZE_CONTENT);
    lv_obj_set_flex_grow(col, 1);
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(col, 2, 0);
    char name[40];
    snprintf(name, sizeof name, "Printer ending %s", c->serial + PRINTER_SERIAL_LEN - 4);
    (void)text(col, FONT_TEXT, COL_TEXT, name);
    char sub[64] = "Set up";
    if (c->expires != 0) {
        int y, m, d;
        civil_from_days((int64_t)(c->expires / 86400), &y, &m, &d);
        snprintf(sub, sizeof sub, "Sign-in valid until %04d-%02d-%02d", y, m, d);
    }
    (void)text(col, FONT_LABEL, COL_DIM, sub);

    (void)button(r, "Remove", COL_HOT, lv_color_mix(COL_HOT, COL_BG, 140), forget_clicked);

    lv_obj_t *again = row_flex(pane, PANE_W, BTN_H + 24, 0);
    lv_obj_set_flex_align(again, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER);
    (void)button(again, "Set up again", COL_COOL, COL_COOL, open_clicked);
    (void)note(pane, "Setting up again replaces this printer. The token is kept on the device and is never shown.", PANE_W);
}

static void draw_not_set_up(lv_obj_t *pane)
{
    lv_obj_t *r = row_flex(pane, PANE_W, ROW_H, 16);
    (void)icon(r, ICON_PRINTER, 24, COL_DIM);
    lv_obj_t *name = text(r, FONT_TEXT, COL_TEXT, "No printer is set up");
    lv_obj_set_flex_grow(name, 1);
    (void)button(r, "Set up printer", COL_COOL, COL_COOL, open_clicked);
    (void)note(pane, "Shows a code and a QR code. Open the page on your phone and enter your Bambu access token there.", PANE_W);
}

static void draw(void)
{
    lv_obj_t *pane = sp.pane;
    sp.valid = nullptr;
    title(pane);
    uint32_t secs = printer_setup_seconds_left(sp.setup);   /* also closes an expired window */
    if (printer_setup_is_open(sp.setup)) {
        draw_code(pane, secs);
    } else if (sp.setup->creds.set) {
        draw_set_up(pane);
    } else {
        draw_not_set_up(pane);
    }
    sp.drawn_rev = sp.setup->revision;
    sp.drawn_secs = secs;
}

static void timer_cb(lv_timer_t *t)
{
    (void)t;
    if (!sp.showing) {
        return;
    }
    uint32_t secs = printer_setup_seconds_left(sp.setup);
    if (sp.setup->revision == sp.drawn_rev && secs == sp.drawn_secs) {
        return;
    }
    if (sp.setup->revision == sp.drawn_rev && sp.valid != nullptr && printer_setup_is_open(sp.setup)) {
        /* only the countdown moved: rebuilding the page every second would also rebuild the QR code's image */
        char left_text[40];
        snprintf(left_text, sizeof left_text, "Valid for %u:%02u", (unsigned)(secs / 60), (unsigned)(secs % 60));
        lv_label_set_text(sp.valid, left_text);
        sp.drawn_secs = secs;
        return;
    }
    lv_obj_clean(sp.pane);
    draw();
}

/* ---- public ---- */

void printer_setup_page_set(printer_setup_t *setup, const char *url)
{
    sp.setup = setup;
    snprintf(sp.url, sizeof sp.url, "%s", url != nullptr ? url : "");
}

bool printer_setup_page_ready(void)
{
    return sp.setup != nullptr;
}

void printer_setup_page_build(lv_obj_t *pane)
{
    if (sp.setup == nullptr) {
        return;
    }
    if (sp.timer == nullptr) {
        sp.timer = lv_timer_create(timer_cb, POLL_MS, NULL);
    }
    sp.pane = pane;
    sp.showing = true;
    draw();
    lv_timer_resume(sp.timer);
}

void printer_setup_page_leave(void)
{
    sp.showing = false;
    sp.valid = nullptr;
    if (sp.timer != nullptr) {
        lv_timer_pause(sp.timer);
    }
}
