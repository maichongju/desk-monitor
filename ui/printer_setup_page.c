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
#define PICK_H   84

static struct {
    printer_setup_t *setup;
    const store_t   *store;       /* STORE_PRINTER_LINK */
    printer_link_t  *link;        /* to tell it what was picked */
    uint16_t         drawn_link;  /* the version of the link record on screen */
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

static void retry_clicked(lv_event_t *e)
{
    (void)e;
    if (sp.link != nullptr) {
        printer_link_retry(sp.link);
    }
}

static void choose_clicked(lv_event_t *e)
{
    if (sp.link != nullptr) {
        printer_link_choose(sp.link, (int)(intptr_t)lv_event_get_user_data(e));
    }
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

/* What the printer link says. False until it has said anything; `version` then is 0. */
static bool link_rec(printer_link_rec_t *lr, uint16_t *version)
{
    store_info_t info = {};
    *version = 0;
    if (sp.store == nullptr || !store_info(sp.store, STORE_PRINTER_LINK, lv_tick_get(), &info)) {
        return false;
    }
    *version = info.version;
    return store_read(sp.store, STORE_PRINTER_LINK, lr, sizeof *lr, lv_tick_get(), nullptr);
}

/* A row of the printer's own state: an icon, two lines, and up to three buttons on the right. */
static void message_row(lv_obj_t *pane, lv_color_t color, const char *head, const char *sub, bool retry, bool again, bool remove)
{
    lv_obj_t *r = row_flex(pane, PANE_W, ROW_H, 16);
    (void)icon(r, ICON_PRINTER, 24, color);
    lv_obj_t *col = box(r, 0, LV_SIZE_CONTENT);
    lv_obj_set_flex_grow(col, 1);
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(col, 2, 0);
    (void)text(col, FONT_TEXT, COL_TEXT, head);
    lv_obj_t *s = text(col, FONT_LABEL, COL_DIM, sub);
    lv_label_set_long_mode(s, LV_LABEL_LONG_DOT);
    lv_obj_set_width(s, lv_pct(100));
    if (retry) {
        (void)button(r, "Try again", COL_COOL, COL_COOL, retry_clicked);
    }
    if (again) {
        (void)button(r, "Set up printer", COL_COOL, COL_COOL, open_clicked);
    }
    if (remove) {
        (void)button(r, "Remove", COL_HOT, lv_color_mix(COL_HOT, COL_BG, 140), forget_clicked);
    }
}

static void draw_set_up(lv_obj_t *pane, unsigned printers_on_account)
{
    const printer_creds_t *c = &sp.setup->creds;
    char mask[PRINTER_SERIAL_MASK_MAX];
    printer_serial_mask(c->serial, mask);
    char sub[64];
    snprintf(sub, sizeof sub, "%s", mask);
    if (c->added != 0) {
        int y, m, d;
        civil_from_days((int64_t)(c->added / 86400), &y, &m, &d);
        size_t n = strlen(sub);
        snprintf(sub + n, sizeof sub - n, "%sset up %04d-%02d-%02d", n > 0 ? " - " : "", y, m, d);
    }
    message_row(pane, COL_OK, c->name[0] != '\0' ? c->name : "Printer", sub, false, false, true);

    lv_obj_t *again = row_flex(pane, PANE_W, BTN_H + 24, 0);
    lv_obj_set_flex_align(again, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER);
    (void)button(again, "Set up again", COL_COOL, COL_COOL, open_clicked);
    (void)note(pane, printers_on_account == 1 ? "Your account has one printer. If you have more later, use Set up again to choose another."
                                              : "Setting up again replaces this printer. The token is kept on the device and is never shown.",
               PANE_W);
}

/* One tappable row per printer of the account. Three fit; more scroll. */
static void draw_choose(lv_obj_t *pane, const printer_link_rec_t *lr)
{
    int shown = lr->count < 3 ? lr->count : 3;
    lv_obj_t *list = box(pane, PANE_W, shown * PICK_H);
    lv_obj_set_scrollable(list, true);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    for (int i = 0; i < lr->count; i++) {
        const printer_device_t *d = &lr->dev[i];
        lv_obj_t *r = row_flex(list, PANE_W, PICK_H, 16);
        if (i > 0) {
            lv_obj_set_style_border_width(r, 1, 0);
            lv_obj_set_style_border_side(r, LV_BORDER_SIDE_TOP, 0);
            lv_obj_set_style_border_color(r, COL_LINE, 0);
            lv_obj_set_style_border_opa(r, LV_OPA_COVER, 0);
        }
        lv_obj_set_style_bg_color(r, COL_PANEL, LV_STATE_PRESSED);
        lv_obj_set_style_bg_opa(r, LV_OPA_COVER, LV_STATE_PRESSED);
        (void)icon(r, ICON_PRINTER, 24, COL_TEXT);

        lv_obj_t *col = box(r, 0, LV_SIZE_CONTENT);
        lv_obj_set_flex_grow(col, 1);
        lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_row(col, 2, 0);
        lv_obj_t *name = text(col, FONT_TEXT, COL_TEXT, d->name);
        lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
        lv_obj_set_width(name, lv_pct(100));
        char mask[PRINTER_SERIAL_MASK_MAX], sub[PRINTER_MODEL_MAX + PRINTER_SERIAL_MASK_MAX + 8];
        printer_serial_mask(d->serial, mask);
        snprintf(sub, sizeof sub, "%s%s%s", d->model, d->model[0] != '\0' ? " - " : "", mask);
        (void)text(col, FONT_LABEL, COL_DIM, sub);

        lv_obj_t *dot = box(r, 10, 10);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(dot, d->online ? COL_OK : COL_FAINT, 0);
        lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
        (void)text(r, FONT_LABEL, d->online ? COL_OK : COL_DIM, d->online ? "Online" : "Offline");
        (void)icon(r, ICON_CHEV, 24, COL_DIM);

        lv_obj_set_clickable(r, true);
        lv_obj_add_event_cb(r, choose_clicked, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }
    lv_obj_t *rm = row_flex(pane, PANE_W, BTN_H + 24, 0);
    lv_obj_set_flex_align(rm, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER);
    (void)button(rm, "Remove", COL_HOT, lv_color_mix(COL_HOT, COL_BG, 140), forget_clicked);
}

/* A token is saved: what the link is doing with it decides what the owner sees. */
static void draw_printer(lv_obj_t *pane)
{
    const printer_creds_t *c = &sp.setup->creds;
    printer_link_rec_t lr = {};
    uint16_t ver;
    bool have = link_rec(&lr, &ver);
    printer_link_state_t st = have ? lr.state : c->serial[0] != '\0' ? PRINTER_LINK_DOWN : PRINTER_LINK_FINDING;
    if (c->serial[0] == '\0' && (st == PRINTER_LINK_OFF || st == PRINTER_LINK_DOWN)) {
        st = PRINTER_LINK_FINDING;   /* just saved: the link has not looked yet */
    }
    switch (st) {
    case PRINTER_LINK_FINDING:
        message_row(pane, COL_DIM, "Looking for your printer", "Asking Bambu which printers are on your account", false, false, false);
        break;
    case PRINTER_LINK_CHOOSE:
        draw_choose(pane, &lr);
        break;
    case PRINTER_LINK_NO_PRINTER:
        message_row(pane, COL_WARN, "No printer on this account", "Add the printer in the Bambu Handy app, then try again", true, false, true);
        break;
    case PRINTER_LINK_UNREACHABLE:
        message_row(pane, COL_WARN, "Cannot reach Bambu", "Trying again in a moment", true, false, true);
        break;
    case PRINTER_LINK_REFUSED:
        message_row(pane, COL_HOT, "Sign in again", "Bambu did not accept the saved sign-in", false, true, true);
        break;
    default:
        draw_set_up(pane, have ? lr.count : 0);
        break;
    }
    sp.drawn_link = ver;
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
        draw_printer(pane);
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
    store_info_t li = {};
    if (sp.store != nullptr && store_info(sp.store, STORE_PRINTER_LINK, lv_tick_get(), &li) && li.version != sp.drawn_link) {
        printer_setup_refresh(sp.setup);   /* the link may have chosen the printer: read its name and serial */
        sp.drawn_link = li.version;
        sp.drawn_rev = (uint32_t)-1;       /* and draw again */
    }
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

void printer_setup_page_set_link(const store_t *store, printer_link_t *link)
{
    sp.store = store;
    sp.link = link;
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
