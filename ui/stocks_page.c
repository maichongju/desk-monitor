#include "stocks_page.h"

#include <stdio.h>
#include <string.h>

#include "clockfmt.h"
#include "pages.h"
#include "shell.h"
#include "stock_add_screen.h"
#include "stocks/stocks_fetch.h"
#include "stocks_style.h"
#include "theme.h"
#include "layout.h"

/* Every number below is measured from docs/mockups/stocks.html (states E1 and G1 to G4, LAYOUT_SCREEN_W x 452 screen, the
 * 40 px bar included), and the colours are the mockup's own: the page does not use the shared theme colours. */

constexpr int LIST_Y = 54;
constexpr int LIST_W = 432;            /* the 460 px column less its 28 px padding */
constexpr int LIST_H = LAYOUT_SCREEN_H - LIST_Y - LAYOUT_EDGE;            /* six rows, ending 10 px above the bottom of the screen */
constexpr int ROW_N = 3;
constexpr int ROW_D = 194;  /* rows are 64.667 px: y = LIST_Y + i * ROW_D / ROW_N */
constexpr int RULE_X = 495;
constexpr int DET_X = 532;
constexpr int DET_W = 712;
constexpr int CC_X = 904;              /* the column of change numbers right of the big price */
constexpr int CHART_Y = 198;
constexpr int CHART_H = 100;
constexpr int AXIS_Y = 300;
constexpr int BOT_RULE_Y = 337;
constexpr int SLIDER_W = 225;
constexpr int SLIDER2_X = 793;
constexpr int RETS_X = 1054;
constexpr int RETS_W = 190;
constexpr int SCROLL_GAP = 18;         /* the list is this much wider than its rows, so the scroll bar sits beside them */
constexpr int EDIT_W = 1208;           /* edit mode: the list takes the whole width */
constexpr int EDIT_RIGHT = LAYOUT_MARGIN + EDIT_W;
constexpr int EDIT_LIST_H = 323;       /* five rows, the buttons below */
constexpr int MAX_MARKS = 5;
constexpr int MAX_BANDS = 4;

typedef struct {
    lv_obj_t *row, *rule, *sym, *price, *arrow, *pct, *chg;
    lv_obj_t *name, *btn[3], *btn_icon[3];   /* edit mode: the company name, move up, move down, remove */
} list_row_t;

typedef enum : uint8_t { EDIT_UP, EDIT_DOWN, EDIT_REMOVE } edit_act_t;

typedef struct {
    lv_obj_t *label, *track, *knob, *lo, *hi;
} slider_t;

static struct {
    settings_t        *settings;
    lv_obj_t          *tile, *root, *list, *rule, *empty, *detail;
    list_row_t         rows[STOCKS_MAX];
    lv_obj_t          *sym, *name, *state, *price, *cur, *arrow, *pct, *chg, *session;
    lv_obj_t          *ref_label, *ref_price, *ref_arrow, *ref_pct;
    lv_obj_t          *trend, *dot, *bands[MAX_BANDS], *lines[MAX_MARKS], *ticks[MAX_MARKS];
    lv_obj_t          *bot_rule;
    lv_obj_t          *add_row;                   /* the last list row: Add stock */
    lv_obj_t          *edit, *edit_count, *edit_add, *edit_done;   /* the panel that replaces the detail in edit mode */
    lv_obj_t          *add_screen;
    bool               editing;
    char               want[STOCK_SYMBOL_MAX];    /* a stock just added: select it when it shows up */
    slider_t           day, wk;
    lv_obj_t          *ret_label[3], *ret_arrow[3], *ret_value[3];
    int32_t            points[STOCK_SLOTS];   /* cents per slot across the axis, LV_CHART_POINT_NONE for a gap */
    int                point_count;
    int32_t            lo, hi, base;          /* the drawn price range and the dashed line; base 0 = none */
    lv_color_t         line_color;
    stocks_rec_t       rec;
    stocks_select_fn_t select_fn;
    void              *select_user;
    char               notified[STOCK_SYMBOL_MAX];   /* the symbol select_fn was last told about */
    int                sel;
    bool               attention;
    struct {
        uint16_t version;
        uint8_t  state;
        int8_t   sel;
        uint8_t  flags;
    } last;
    bool have_last;
} sp;

/* ---- helpers ---- */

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

static lv_obj_t *fill_box(lv_obj_t *parent, int x, int y, int w, int h, lv_color_t c, lv_opa_t opa, int radius)
{
    lv_obj_t *o = box(parent, x, y, w, h);
    lv_obj_set_style_bg_color(o, c, 0);
    lv_obj_set_style_bg_opa(o, opa, 0);
    lv_obj_set_style_radius(o, radius, 0);
    return o;
}

/* A label whose line box is centred on the mockup's text box (top `y`, height `h`), so the glyphs land
 * where the browser put them. */
static lv_obj_t *text(lv_obj_t *parent, const lv_font_t *font, lv_color_t color, int x, int y, int h)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_label_set_text(l, "");
    lv_obj_set_pos(l, x, y + (h - (int)lv_font_get_line_height(font)) / 2);
    return l;
}

static lv_obj_t *icon(lv_obj_t *parent, int px)
{
    lv_obj_t *img = lv_image_create(parent);
    lv_image_set_src(img, px == 24 ? icons_24[ICON_AUP] : icons_20[ICON_AUP]);
    lv_obj_set_style_image_recolor_opa(img, LV_OPA_COVER, 0);
    return img;
}

static lv_color_t dir_color(int32_t v)
{
    return v < 0 ? DOWN : UP;
}

static void set_arrow(lv_obj_t *arrow, int px, int32_t v)
{
    lv_image_set_src(arrow, (px == 24 ? icons_24 : icons_20)[v < 0 ? ICON_ADN : ICON_AUP]);
    lv_obj_set_style_image_recolor(arrow, dir_color(v), 0);
}

/* A label that ends at `right`; returns its x. */
static int put_right(lv_obj_t *label, int right, const char *s)
{
    lv_label_set_text(label, s);
    lv_obj_update_layout(label);
    int x = right - lv_obj_get_width(label);
    lv_obj_set_x(label, x);
    return x;
}

/* An arrow and a value ending at `right`: the arrow is `px` wide, `gap` before the value, with its top
 * at `arrow_y`. */
static void put_dir(lv_obj_t *arrow, int px, int gap, int arrow_y, lv_obj_t *label, int right, opt_i32_t v,
                    const char *s)
{
    if (!v.valid) {
        lv_obj_set_hidden(arrow, true);
        put_right(label, right, "--");
        lv_obj_set_style_text_color(label, DIM, 0);
        return;
    }
    int x = put_right(label, right, s);
    lv_obj_set_style_text_color(label, dir_color(v.v), 0);
    set_arrow(arrow, px, v.v);
    lv_obj_set_hidden(arrow, false);
    lv_obj_set_pos(arrow, x - gap - px, arrow_y);
}

static void put_dir_left(lv_obj_t *arrow, int px, int gap, int arrow_y, lv_obj_t *label, int left, opt_i32_t v,
                         const char *s)
{
    lv_label_set_text(label, v.valid ? s : "--");
    lv_obj_set_x(label, left + px + gap);
    lv_obj_set_style_text_color(label, v.valid ? dir_color(v.v) : DIM, 0);
    lv_obj_set_hidden(arrow, !v.valid);
    if (v.valid) {
        set_arrow(arrow, px, v.v);
        lv_obj_set_pos(arrow, left, arrow_y);
    }
}

static void fmt_price(char *b, size_t n, opt_i32_t v)
{
    if (v.valid) {
        stocks_fmt_price(b, n, v.v);
    } else {
        snprintf(b, n, "--");
    }
}

static int row_y(int i)
{
    return LIST_Y + i * ROW_D / ROW_N;
}

/* ---- list ---- */

static void request_redraw(void)
{
    sp.have_last = false;
}

static void row_event(lv_event_t *e)
{
    if (!sp.editing) {
        stocks_page_select((int)(intptr_t)lv_event_get_user_data(e));
    }
}

static void enter_edit(lv_event_t *e)
{
    (void)e;
    if (!sp.editing && stock_add_screen_is_open() == false) {
        sp.editing = true;
        request_redraw();
    }
}

static void leave_edit(void)
{
    if (sp.editing) {
        sp.editing = false;
        request_redraw();
    }
}

/* Moves or removes row `i` of the watchlist; the list in the settings is the one edit mode shows, so it
 * follows at once. */
static void edit_event(lv_event_t *e)
{
    int packed = (int)(intptr_t)lv_event_get_user_data(e), i = packed / 4, act = packed % 4;
    const char *list[STOCKS_MAX];
    int n = settings_watch_count(sp.settings);
    if (i >= n) {
        return;
    }
    for (int k = 0; k < n; k++) {
        list[k] = settings_watch_symbol(sp.settings, k);
    }
    if (act == EDIT_REMOVE) {
        for (int k = i; k + 1 < n; k++) {
            list[k] = list[k + 1];
        }
        n--;
    } else {
        int j = act == EDIT_UP ? i - 1 : i + 1;
        if (j < 0 || j >= n) {
            return;
        }
        const char *t = list[i];
        list[i] = list[j];
        list[j] = t;
    }
    settings_set_watchlist(sp.settings, list, (size_t)n, lv_tick_get());
}

static void add_clicked(lv_event_t *e)
{
    (void)e;
    stock_add_screen_open();
}

static void done_clicked(lv_event_t *e)
{
    (void)e;
    leave_edit();
}

static void build_list(void)
{
    sp.list = box(sp.root, LAYOUT_MARGIN, LIST_Y, LIST_W + SCROLL_GAP, LIST_H);
    lv_obj_set_scrollable(sp.list, true);
    lv_obj_set_scroll_dir(sp.list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(sp.list, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_bg_color(sp.list, MIST, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(sp.list, 71, LV_PART_SCROLLBAR);
    lv_obj_set_style_width(sp.list, 4, LV_PART_SCROLLBAR);
    lv_obj_set_style_radius(sp.list, 2, LV_PART_SCROLLBAR);
    for (int i = 0; i < STOCKS_MAX; i++) {
        list_row_t *r = &sp.rows[i];
        int top = row_y(i) - LIST_Y, h = row_y(i + 1) - row_y(i);
        r->row = fill_box(sp.list, 0, top, LIST_W, h, SELECT, LV_OPA_TRANSP, 8);
        lv_obj_set_clickable(r->row, true);
        lv_obj_add_event_cb(r->row, row_event, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        r->rule = fill_box(r->row, 0, 0, LIST_W, 1, MIST, 31, 0);   /* the 1 px line above the row */
        /* columns, from the row's left edge: symbol at 16, price ends at 267, changes end at 421 */
        r->sym = text(r->row, FONT_TEXT, MIST, 16, 18, 26);
        r->price = text(r->row, FONT_VALUE, MIST, 156, 16, 30);
        r->arrow = icon(r->row, 20);
        r->pct = text(r->row, FONT_TEXT, UP, 0, 7, 26);
        r->chg = text(r->row, FONT_LABEL, UP, 0, 34, 22);
        lv_obj_set_style_text_opa(r->chg, 217, 0);   /* opacity .85 */
        lv_obj_add_event_cb(r->row, enter_edit, LV_EVENT_LONG_PRESSED, nullptr);

        /* edit mode: the company name, then three 46 px buttons at 267, 321 and 375 */
        r->name = text(r->row, FONT_LABEL, DIM, 160, 20, 22);
        lv_obj_set_width(r->name, 95);   /* up to the buttons, then dots */
        lv_label_set_long_mode(r->name, LV_LABEL_LONG_DOT);
        lv_obj_set_height(r->name, (int)lv_font_get_line_height(FONT_LABEL));
        static const icon_t ids[3] = {ICON_CHEV, ICON_CHEV, ICON_CLOSE};
        for (int k = 0; k < 3; k++) {
            lv_obj_t *b = box(r->row, 267 + k * 54, 8, 46, 46);
            r->btn[k] = b;
            lv_obj_set_style_radius(b, 10, 0);
            lv_obj_set_style_border_width(b, 1, 0);
            lv_obj_set_style_border_color(b, k == EDIT_REMOVE ? DOWN : MIST, 0);
            lv_obj_set_style_border_opa(b, k == EDIT_REMOVE ? 140 : 31, 0);   /* .55 and .12 */
            lv_obj_set_style_bg_color(b, MIST, LV_STATE_PRESSED);
            lv_obj_set_style_bg_opa(b, 31, LV_STATE_PRESSED);
            lv_obj_set_clickable(b, true);
            lv_obj_add_event_cb(b, edit_event, LV_EVENT_CLICKED, (void *)(intptr_t)(i * 4 + k));
            lv_obj_t *img = lv_image_create(b);
            lv_image_set_src(img, icons_24[ids[k]]);
            lv_obj_set_style_image_recolor(img, k == EDIT_REMOVE ? DOWN : MIST, 0);
            lv_obj_set_style_image_recolor_opa(img, LV_OPA_COVER, 0);
            if (k != EDIT_REMOVE) {   /* the chevron points right: up is -90 degrees, down is 90 */
                lv_image_set_pivot(img, 12, 12);
                lv_image_set_rotation(img, k == EDIT_UP ? 2700 : 900);
            }
            lv_obj_center(img);
            r->btn_icon[k] = img;
        }
    }

    /* The last row: Add stock, in the cool blue, after the last stock. */
    sp.add_row = fill_box(sp.list, 0, 0, LIST_W, 62, SELECT, LV_OPA_TRANSP, 8);
    lv_obj_set_clickable(sp.add_row, true);
    lv_obj_add_event_cb(sp.add_row, add_clicked, LV_EVENT_CLICKED, nullptr);
    (void)fill_box(sp.add_row, 0, 0, LIST_W, 1, MIST, 31, 0);
    lv_obj_t *plus = icon(sp.add_row, 24);
    lv_image_set_src(plus, icons_24[ICON_PLUS]);
    lv_obj_set_style_image_recolor(plus, COL_COOL, 0);
    lv_obj_set_pos(plus, 16, 20);
    lv_label_set_text(text(sp.add_row, FONT_TEXT, COL_COOL, 54, 19, 26), "Add stock");
}

/* The company name of a symbol from the last record, or "" while it has not arrived. */
static const char *name_of(const char *symbol)
{
    for (int i = 0; i < sp.rec.count; i++) {
        if (strcmp(sp.rec.s[i].symbol, symbol) == 0 && sp.rec.s[i].have) {
            return sp.rec.s[i].name;
        }
    }
    return "";
}

/* A row in edit mode: symbol, name and the buttons; the first cannot move up and the last cannot move down. */
static void render_edit_row(int i, int n)
{
    list_row_t *r = &sp.rows[i];
    lv_obj_t *normal[] = {r->price, r->arrow, r->pct, r->chg};
    for (size_t k = 0; k < sizeof normal / sizeof normal[0]; k++) {
        lv_obj_set_hidden(normal[k], true);
    }
    lv_obj_set_hidden(r->name, false);
    for (int k = 0; k < 3; k++) {
        lv_obj_set_hidden(r->btn[k], false);
    }
    lv_obj_set_style_bg_opa(r->row, LV_OPA_TRANSP, 0);
    lv_obj_set_hidden(r->rule, i == 0);
    const char *symbol = settings_watch_symbol(sp.settings, i);
    lv_label_set_text(r->sym, symbol);
    lv_label_set_text(r->name, name_of(symbol));
    lv_obj_set_style_opa(r->btn[EDIT_UP], i == 0 ? 77 : LV_OPA_COVER, 0);   /* .3 */
    lv_obj_set_style_opa(r->btn[EDIT_DOWN], i == n - 1 ? 77 : LV_OPA_COVER, 0);
}

static void render_row(int i, const stock_t *s, bool selected, bool prev_selected)
{
    list_row_t *r = &sp.rows[i];
    char b[40];
    lv_obj_set_hidden(r->price, false);
    lv_obj_set_hidden(r->pct, false);
    lv_obj_set_hidden(r->chg, false);
    lv_obj_set_hidden(r->name, true);
    for (int k = 0; k < 3; k++) {
        lv_obj_set_hidden(r->btn[k], true);
    }
    lv_obj_set_style_bg_opa(r->row, selected ? 23 : LV_OPA_TRANSP, 0);
    lv_obj_set_hidden(r->rule, i == 0 || selected || prev_selected);
    lv_label_set_text(r->sym, s->symbol);
    bool have = s->have && s->price.valid;
    fmt_price(b, sizeof b, have ? s->price : (opt_i32_t){});
    put_right(r->price, 267, b);
    lv_obj_set_style_text_color(r->price, have ? MIST : DIM, 0);
    stocks_fmt_pct_abs(b, sizeof b, s->pct.v);
    put_dir(r->arrow, 20, 6, 10, r->pct, 421, have ? s->pct : (opt_i32_t){}, b);
    if (have && s->chg.valid) {
        stocks_fmt_change(b, sizeof b, s->chg.v);
        put_right(r->chg, 421, b);
        lv_obj_set_style_text_color(r->chg, dir_color(s->chg.v), 0);
    } else {
        put_right(r->chg, 421, "");
    }
}

/* ---- detail ---- */

static void build_slider(slider_t *sl, int x, const char *name)
{
    lv_obj_t *p = sp.detail;
    sl->label = text(p, FONT_LABEL, DIM, x, 358, 30);
    lv_label_set_text(sl->label, name);
    sl->track = fill_box(p, x, 398, SLIDER_W, 6, MIST, 26, 3);
    sl->knob = fill_box(p, x, 394, 14, 14, MIST, LV_OPA_COVER, LV_RADIUS_CIRCLE);
    sl->lo = text(p, FONT_TEXT, MIST, x, 410, 30);
    sl->hi = text(p, FONT_TEXT, MIST, x, 410, 30);
}

static void render_slider(slider_t *sl, int x, opt_i32_t lo, opt_i32_t hi, opt_i32_t at)
{
    bool ok = lo.valid && hi.valid && hi.v > lo.v;
    lv_obj_t *all[] = {sl->label, sl->track, sl->knob, sl->lo, sl->hi};
    for (size_t i = 0; i < sizeof all / sizeof all[0]; i++) {
        lv_obj_set_hidden(all[i], !ok);
    }
    if (!ok) {
        return;
    }
    char b[24];
    stocks_fmt_price(b, sizeof b, lo.v);
    lv_label_set_text(sl->lo, b);
    stocks_fmt_price(b, sizeof b, hi.v);
    put_right(sl->hi, x + SLIDER_W, b);
    int64_t v = at.valid ? at.v : lo.v;
    v = v < lo.v ? lo.v : v > hi.v ? hi.v : v;
    lv_obj_set_x(sl->knob, x + (int)((v - lo.v) * SLIDER_W / (hi.v - lo.v)) - 7);
    lv_obj_set_hidden(sl->knob, !at.valid);
}

/* y of a price inside the trend object. */
static int trend_y(const lv_area_t *a, int32_t v)
{
    return a->y1 + (int)((int64_t)(sp.hi - v) * (CHART_H - 1) / (sp.hi - sp.lo));
}

static int trend_x(const lv_area_t *a, int i)
{
    return a->x1 + (sp.point_count > 1 ? i * (DET_W - 1) / (sp.point_count - 1) : 0);
}

/* The mockup's trend: the dashed base line, the area under the line fading from 28 percent to nothing, and
 * the line itself, 3 px with round ends. */
static void trend_draw(lv_event_t *e)
{
    if (sp.point_count < 2 || sp.hi <= sp.lo) {
        return;
    }
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(lv_event_get_target_obj(e), &a);
    int bottom = a.y2;

    if (sp.base > 0) {
        lv_draw_line_dsc_t d;
        lv_draw_line_dsc_init(&d);
        d.color = DIM;
        d.opa = LV_OPA_50;
        d.width = 2;
        d.dash_width = 5;
        d.dash_gap = 6;
        int y = trend_y(&a, sp.base);
        d.p1 = (lv_point_precise_t){(lv_value_precise_t)a.x1, (lv_value_precise_t)y};
        d.p2 = (lv_point_precise_t){(lv_value_precise_t)a.x2, (lv_value_precise_t)y};
        lv_draw_line(layer, &d);
    }

    int top = bottom;
    for (int i = 0; i < sp.point_count; i++) {
        if (sp.points[i] != LV_CHART_POINT_NONE && trend_y(&a, sp.points[i]) < top) {
            top = trend_y(&a, sp.points[i]);
        }
    }
    /* area: 1 px strips from the line down to the bottom */
    /* A missing slot is a missing sample, not a break: the line joins the points either side of it. */
    int prev = -1;
    for (int i = 0; i < sp.point_count; i++) {
        if (sp.points[i] == LV_CHART_POINT_NONE) {
            continue;
        }
        int from = prev;
        prev = i;
        if (from < 0) {
            continue;
        }
        int x0 = trend_x(&a, from), x1 = trend_x(&a, i);
        int y0 = trend_y(&a, sp.points[from]), y1 = trend_y(&a, sp.points[i]);
        for (int x = x0; x < x1; x++) {
            int y = y0 + (y1 - y0) * (x - x0) / (x1 - x0);
            lv_draw_rect_dsc_t r;
            lv_draw_rect_dsc_init(&r);
            r.bg_grad.dir = LV_GRAD_DIR_VER;
            r.bg_grad.stops_count = 2;
            int fade = bottom > top ? 71 * (bottom - y) / (bottom - top) : 71;   /* the gradient runs over the line's own extent */
            r.bg_grad.stops[0] = (lv_gradient_stop_t){.color = sp.line_color, .opa = (lv_opa_t)fade, .frac = 0};
            r.bg_grad.stops[1] = (lv_gradient_stop_t){.color = sp.line_color, .opa = LV_OPA_TRANSP, .frac = 255};
            lv_area_t strip = {x, y, x, bottom};
            lv_draw_rect(layer, &r, &strip);
        }
    }
    prev = -1;
    for (int i = 0; i < sp.point_count; i++) {
        if (sp.points[i] == LV_CHART_POINT_NONE) {
            continue;
        }
        int from = prev;
        prev = i;
        if (from < 0) {
            continue;
        }
        lv_draw_line_dsc_t d;
        lv_draw_line_dsc_init(&d);
        d.color = sp.line_color;
        d.width = 3;
        d.round_start = d.round_end = true;
        d.p1 = (lv_point_precise_t){(lv_value_precise_t)trend_x(&a, from),
                                    (lv_value_precise_t)trend_y(&a, sp.points[from])};
        d.p2 = (lv_point_precise_t){(lv_value_precise_t)trend_x(&a, i), (lv_value_precise_t)trend_y(&a, sp.points[i])};
        lv_draw_line(layer, &d);
    }
}

static void build_detail(void)
{
    lv_obj_t *p = sp.detail = box(sp.root, 0, 0, LAYOUT_SCREEN_W, LAYOUT_SCREEN_H);
    sp.sym = text(p, FONT_TEXT, MIST, DET_X, 54, 26);
    sp.name = text(p, FONT_LABEL, DIM, DET_X, 57, 22);
    sp.state = text(p, FONT_LABEL, DIM, 0, 57, 22);
    sp.price = text(p, FONT_HERO, MIST, DET_X, 86, 106);
    lv_obj_set_style_text_letter_space(sp.price, -4, 0);   /* letter-spacing -.04em */
    sp.cur = text(p, FONT_LABEL, DIM, CC_X, 79, 20);
    sp.arrow = icon(p, 24);
    sp.pct = text(p, FONT_VALUE, UP, 0, 101, 33);
    sp.chg = text(p, FONT_TEXT, UP, CC_X, 136, 26);
    sp.session = text(p, FONT_LABEL, DIM, CC_X, 164, 22);
    sp.ref_label = text(p, FONT_LABEL, DIM, 0, 106, 22);
    sp.ref_price = text(p, FONT_VALUE, DIM, 0, 130, 30);
    sp.ref_arrow = icon(p, 20);
    sp.ref_pct = text(p, FONT_TEXT, UP, 0, 162, 26);

    /* The trend: dark bands (black at 20 percent), a line at each session
     * boundary, the dashed base line, the area under the line, the line, and the last point. */
    for (int i = 0; i < MAX_BANDS; i++) {
        sp.bands[i] = fill_box(p, 0, CHART_Y, 0, CHART_H, lv_color_black(), 51, 0);
    }
    for (int i = 0; i < MAX_MARKS; i++) {
        sp.lines[i] = fill_box(p, 0, CHART_Y, 1, CHART_H, DIM, 77, 0);
        sp.ticks[i] = text(p, FONT_LABEL, DIM, 0, AXIS_Y, 22);
    }
    sp.trend = box(p, DET_X, CHART_Y, DET_W, CHART_H);
    lv_obj_add_event_cb(sp.trend, trend_draw, LV_EVENT_DRAW_MAIN, nullptr);
    sp.dot = fill_box(p, 0, 0, 12, 12, MIST, LV_OPA_COVER, LV_RADIUS_CIRCLE);

    sp.bot_rule = fill_box(p, DET_X, BOT_RULE_Y, DET_W, 1, MIST, 20, 0);
    build_slider(&sp.day, DET_X, "Day");
    build_slider(&sp.wk, SLIDER2_X, "52 wk");
    static const char *const names[3] = {"5D", "3M", "YTD"};
    for (int i = 0; i < 3; i++) {
        int y = 359 + i * 27;
        sp.ret_label[i] = text(p, FONT_LABEL, DIM, RETS_X, y, 27);
        lv_label_set_text(sp.ret_label[i], names[i]);
        sp.ret_arrow[i] = icon(p, 20);
        sp.ret_value[i] = text(p, FONT_TEXT, UP, 0, y, 27);
    }
}

/* "9:30", "16:00", or "4:00 AM" with the 12-hour setting. */
static void clock_text(char *b, size_t n, int minute, bool h12)
{
    if (!h12) {
        snprintf(b, n, "%d:%02d", minute / 60, minute % 60);
        return;
    }
    char t[16], suffix[4];
    clockfmt_time(t, sizeof t, suffix, sizeof suffix, minute / 60, minute % 60, false);
    snprintf(b, n, suffix[0] != '\0' ? "%s %s" : "%s", t, suffix);
}

static int axis_x(int minute, stock_axis_t ax)
{
    return (minute - ax.from_min) * DET_W / (ax.to_min - ax.from_min);
}

static void hide_trend(void)
{
    lv_obj_set_hidden(sp.trend, true);
    lv_obj_set_hidden(sp.dot, true);
    for (int i = 0; i < MAX_BANDS; i++) {
        lv_obj_set_hidden(sp.bands[i], true);
    }
    for (int i = 0; i < MAX_MARKS; i++) {
        lv_obj_set_hidden(sp.lines[i], true);
        lv_obj_set_hidden(sp.ticks[i], true);
    }
}

static void render_trend(const stock_t *s, bool extended, bool h12)
{
    size_t n;
    const session_row_t *rows = stocks_sessions(stocks_market(s->symbol), &n);
    uint8_t trend = stocks_trend_sessions(stocks_market(s->symbol));   /* what the provider draws */
    stock_axis_t ax = stocks_axis(rows, n, trend, extended);

    /* Bands: every drawn session outside regular hours is a dark band. */
    int band = 0;
    int marks[2 * 8 + 2], mark_count = 0;
    marks[mark_count++] = ax.from_min;
    for (size_t i = 0; i < n; i++) {
        bool regular = rows[i].session == STOCK_REGULAR;
        if (!(trend & STOCK_SESSION_BIT(rows[i].session)) || (!regular && !extended)) {
            continue;
        }
        if (rows[i].session != STOCK_REGULAR && band < MAX_BANDS) {
            int x0 = axis_x(rows[i].from_min, ax), x1 = axis_x(rows[i].to_min, ax);
            lv_obj_set_x(sp.bands[band], DET_X + x0);
            lv_obj_set_width(sp.bands[band], x1 - x0);
            lv_obj_set_style_bg_opa(sp.bands[band], 51, 0);
            lv_obj_set_hidden(sp.bands[band], false);
            band++;
        }
        for (int e = 0; e < 2; e++) {
            int m = e == 0 ? rows[i].from_min : rows[i].to_min;
            bool known = m <= ax.from_min || m >= ax.to_min;
            for (int k = 0; k < mark_count; k++) {
                known = known || marks[k] == m;
            }
            if (!known && mark_count < 2 * 8) {
                marks[mark_count++] = m;
            }
        }
    }
    marks[mark_count++] = ax.to_min;
    for (; band < MAX_BANDS; band++) {
        lv_obj_set_hidden(sp.bands[band], true);
    }
    for (int i = 1; i < mark_count; i++) {
        for (int k = i; k > 0 && marks[k] < marks[k - 1]; k--) {
            int t = marks[k];
            marks[k] = marks[k - 1];
            marks[k - 1] = t;
        }
    }
    /* A label and a line at every session boundary; the axis ends are labelled only when they are a
     * boundary of their own (not midnight), and get no line. Crowded labels are left out. */
    int shown = 0, last_right = -1000;
    for (int i = 0; i < mark_count && shown < MAX_MARKS; i++) {
        int m = marks[i];
        if (m <= 0 || m >= 24 * 60) {
            continue;
        }
        int x = axis_x(m, ax);
        char b[16];
        clock_text(b, sizeof b, m, h12);
        lv_label_set_text(sp.ticks[shown], b);
        lv_obj_update_layout(sp.ticks[shown]);
        int w = lv_obj_get_width(sp.ticks[shown]);
        int lx = x - w / 2;
        lx = lx < 0 ? 0 : lx + w > DET_W ? DET_W - w : lx;
        if (lx - last_right < 12) {
            continue;
        }
        lv_obj_set_x(sp.ticks[shown], DET_X + lx);
        lv_obj_set_x(sp.lines[shown], DET_X + (x <= 0 ? 0 : x >= DET_W ? DET_W - 1 : x));
        lv_obj_set_hidden(sp.ticks[shown], false);
        lv_obj_set_hidden(sp.lines[shown], x <= 0 || x >= DET_W);
        last_right = lx + w;
        shown++;
    }
    for (; shown < MAX_MARKS; shown++) {
        lv_obj_set_hidden(sp.ticks[shown], true);
        lv_obj_set_hidden(sp.lines[shown], true);
    }

    /* The line: one point per 5-minute slot across the axis, gaps where there is no price. */
    int first = ax.from_min / STOCK_SLOT_MIN, count = (ax.to_min - ax.from_min) / STOCK_SLOT_MIN;
    int32_t lo = INT32_MAX, hi = INT32_MIN;
    int last = -1;
    for (int i = 0; i < count; i++) {
        int32_t v = s->series[first + i];
        sp.points[i] = v > 0 ? v : LV_CHART_POINT_NONE;
        if (v > 0) {
            lo = v < lo ? v : lo;
            hi = v > hi ? v : hi;
            last = i;
        }
    }
    if (s->base.valid && last >= 0) {
        lo = s->base.v < lo ? s->base.v : lo;
        hi = s->base.v > hi ? s->base.v : hi;
    }
    bool drawn = last >= 0;
    lv_obj_set_hidden(sp.trend, !drawn);
    lv_obj_set_hidden(sp.dot, !drawn);
    if (!drawn) {
        return;
    }
    int32_t pad = (hi - lo) / 10 + 1;
    sp.lo = lo - pad;
    sp.hi = hi + pad;
    sp.base = s->base.valid ? s->base.v : 0;
    sp.point_count = count;
    sp.line_color = dir_color(s->pct.valid ? s->pct.v : 0);
    lv_obj_invalidate(sp.trend);
    int dx = count > 1 ? last * (DET_W - 1) / (count - 1) : 0;
    int dy = CHART_Y + (int)((int64_t)(sp.hi - sp.points[last]) * (CHART_H - 1) / (sp.hi - sp.lo));
    lv_obj_set_pos(sp.dot, DET_X + dx - 6, dy - 6);
}

/* The three returns are always on the page: a dash until the value arrives, never an empty space. */
static void render_returns(const stock_t *s, bool have)
{
    opt_i32_t rets[3] = {s->ret_5d, s->ret_3m, s->ret_ytd};
    for (int i = 0; i < 3; i++) {
        char b[24];
        lv_obj_set_hidden(sp.ret_label[i], false);
        lv_obj_set_hidden(sp.ret_value[i], false);
        opt_i32_t v = have ? rets[i] : (opt_i32_t){};
        stocks_fmt_return(b, sizeof b, v.v);
        put_dir(sp.ret_arrow[i], 20, 4, 359 + i * 27 + 4, sp.ret_value[i], RETS_X + RETS_W, v, b);
    }
}

static void render_detail(const stock_t *s, bool extended, bool h12)
{
    char b[48];
    lv_label_set_text(sp.sym, s->symbol);
    lv_obj_update_layout(sp.sym);
    lv_obj_set_x(sp.name, DET_X + lv_obj_get_width(sp.sym) + 14);
    bool have = s->have && s->price.valid;
    lv_label_set_text(sp.name, have ? s->name : "");
    lv_label_set_text(sp.state, "");
    lv_obj_t *vary[] = {sp.cur, sp.arrow, sp.pct, sp.chg, sp.session, sp.ref_label, sp.ref_price, sp.ref_arrow,
                        sp.ref_pct, sp.bot_rule};
    if (!have) {
        lv_label_set_text(sp.price, "--");
        lv_obj_set_style_text_color(sp.price, DIM, 0);
        for (size_t i = 0; i < sizeof vary / sizeof vary[0]; i++) {
            lv_obj_set_hidden(vary[i], true);
        }
        hide_trend();
        render_slider(&sp.day, DET_X, (opt_i32_t){}, (opt_i32_t){}, (opt_i32_t){});
        render_slider(&sp.wk, SLIDER2_X, (opt_i32_t){}, (opt_i32_t){}, (opt_i32_t){});
        render_returns(s, false);
        return;
    }
    for (size_t i = 0; i < sizeof vary / sizeof vary[0]; i++) {
        lv_obj_set_hidden(vary[i], false);
    }

    put_right(sp.state, DET_X + DET_W, stocks_session_word(s->session));
    fmt_price(b, sizeof b, s->price);
    lv_label_set_text(sp.price, b);
    lv_obj_set_style_text_color(sp.price, MIST, 0);
    lv_label_set_text(sp.cur, s->currency);

    /* live change, in the column right of the price: percent at 30 px, then the money change, then the session */
    stocks_fmt_pct_abs(b, sizeof b, s->pct.v);
    put_dir_left(sp.arrow, 24, 8, 101 + 4, sp.pct, CC_X, s->pct, b);
    if (s->chg.valid) {
        stocks_fmt_change(b, sizeof b, s->chg.v);
        lv_label_set_text(sp.chg, b);
        lv_obj_set_style_text_color(sp.chg, dir_color(s->chg.v), 0);
    } else {
        lv_label_set_text(sp.chg, "");
    }
    static const char *const SESSION_NOTE[] = {"closed", "pre-market", "", "after hours", "overnight"};
    lv_label_set_text(sp.session, SESSION_NOTE[s->session]);

    /* the reference close at the right edge: "prev close" in regular hours, pre-market and when closed,
     * "close" after hours and overnight */
    bool show_ref = s->ref_price.valid;
    lv_obj_set_hidden(sp.ref_label, !show_ref);
    lv_obj_set_hidden(sp.ref_price, !show_ref);
    lv_obj_set_hidden(sp.ref_arrow, !show_ref);
    lv_obj_set_hidden(sp.ref_pct, !show_ref);
    if (show_ref) {
        int right = DET_X + DET_W;
        put_right(sp.ref_label, right, s->ref_is_close ? "close" : "prev close");
        fmt_price(b, sizeof b, s->ref_price);
        put_right(sp.ref_price, right, b);
        stocks_fmt_pct_abs(b, sizeof b, s->ref_pct.v);
        put_dir(sp.ref_arrow, 20, 6, 162 + 3, sp.ref_pct, right, s->ref_pct, b);
    }

    render_trend(s, extended, h12);
    render_slider(&sp.day, DET_X, s->day_low, s->day_high, s->price);
    render_slider(&sp.wk, SLIDER2_X, s->wk_low, s->wk_high, s->price);

    render_returns(s, true);
}

/* ---- the page ---- */

typedef enum : uint8_t { LOADING, LIVE, STALE } state_t;

/* The edit panel (mockup G2): the count, a hint and the two buttons, in place of the detail. */
static void build_edit_panel(void)
{
    lv_obj_t *p = sp.edit = box(sp.root, 0, 0, LAYOUT_SCREEN_W, LAYOUT_SCREEN_H);
    /* Edit mode uses the whole width: the list above, and under it the title and hint at the left and the count,
     * Add stock and Done at the right. */
    lv_label_set_text(text(p, FONT_TEXT, MIST, LAYOUT_MARGIN, 390, 26), "Edit watchlist");
    lv_label_set_text(text(p, FONT_LABEL, DIM, LAYOUT_MARGIN, 420, 22), "Tap the red cross to remove a stock. Use the arrows to change the order.");
    sp.edit_count = text(p, FONT_LABEL, DIM, 0, 405, 22);

    /* Add stock: outlined, 22 px of padding either side of the plus, 10 px to the word. Done: filled, 104 px. */
    lv_obj_t *label = text(p, FONT_TEXT, COL_COOL, 0, 0, 0);
    lv_label_set_text(label, "Add stock");
    lv_obj_update_layout(label);
    int add_w = 2 + 44 + 24 + 10 + lv_obj_get_width(label);
    sp.edit_add = box(p, EDIT_RIGHT - 104 - 16 - add_w, 390, add_w, 52);
    lv_obj_set_style_border_width(sp.edit_add, 1, 0);
    lv_obj_set_style_border_color(sp.edit_add, COL_COOL, 0);
    lv_obj_set_style_radius(sp.edit_add, 10, 0);
    lv_obj_set_style_bg_color(sp.edit_add, COL_COOL, LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(sp.edit_add, 31, LV_STATE_PRESSED);
    lv_obj_set_clickable(sp.edit_add, true);
    lv_obj_add_event_cb(sp.edit_add, add_clicked, LV_EVENT_CLICKED, nullptr);
    lv_obj_t *plus = icon(sp.edit_add, 24);
    lv_image_set_src(plus, icons_24[ICON_PLUS]);
    lv_obj_set_style_image_recolor(plus, COL_COOL, 0);
    lv_obj_set_pos(plus, 22, 13);
    lv_obj_set_parent(label, sp.edit_add);
    lv_obj_set_pos(label, 22 + 24 + 10, (50 - (int)lv_font_get_line_height(FONT_TEXT)) / 2);

    sp.edit_done = fill_box(p, EDIT_RIGHT - 104, 390, 104, 52, COL_COOL, LV_OPA_COVER, 10);
    lv_obj_set_style_bg_opa(sp.edit_done, LV_OPA_80, LV_STATE_PRESSED);
    lv_obj_set_clickable(sp.edit_done, true);
    lv_obj_add_event_cb(sp.edit_done, done_clicked, LV_EVENT_CLICKED, nullptr);
    lv_obj_t *done = text(sp.edit_done, FONT_TEXT, lv_color_hex(0x06101C), 0, 0, 0);
    lv_label_set_text(done, "Done");
    lv_obj_center(done);
}

static void render(const stocks_rec_t *rec, state_t state, bool have)
{
    sp.rec = *rec;
    sp.sel = sp.sel >= rec->count ? rec->count - 1 : sp.sel;
    sp.sel = sp.sel < 0 ? 0 : sp.sel;
    /* a stock just added is selected as soon as the record has it */
    if (sp.want[0] != '\0') {
        for (int i = 0; i < rec->count; i++) {
            if (strcmp(rec->s[i].symbol, sp.want) == 0) {
                sp.sel = i;
                sp.want[0] = '\0';
                lv_obj_update_layout(sp.list);
                lv_obj_scroll_to_view(sp.rows[i].row, LV_ANIM_OFF);
            }
        }
    }
    int n = sp.editing ? settings_watch_count(sp.settings) : rec->count;
    int w = sp.editing ? EDIT_W : LIST_W;
    lv_obj_set_size(sp.list, w + SCROLL_GAP, sp.editing ? EDIT_LIST_H : LIST_H);
    for (int i = 0; i < STOCKS_MAX; i++) {
        list_row_t *r = &sp.rows[i];
        lv_obj_set_width(r->row, w);
        lv_obj_set_width(r->rule, w);
        for (int k = 0; k < 3; k++) {
            lv_obj_set_x(r->btn[k], w - 10 - 46 * (3 - k) - 8 * (2 - k) - (sp.editing ? 0 : 0));
        }
        lv_obj_set_width(r->name, sp.editing ? w - 160 - 12 - 3 * 46 - 2 * 8 - 10 : 95);
    }
    bool loading = !have;
    bool detail = !loading && !sp.editing && rec->count > 0;
    lv_obj_set_hidden(sp.empty, !(loading || (rec->count == 0 && !sp.editing)));
    lv_obj_set_width(sp.empty, loading ? LAYOUT_SCREEN_W : DET_W);
    lv_obj_set_x(sp.empty, loading ? 0 : DET_X);
    lv_label_set_text(sp.empty, loading ? "Loading" : "No stocks in the watchlist");
    lv_obj_set_hidden(sp.list, loading);
    lv_obj_set_hidden(sp.rule, loading || sp.editing);
    lv_obj_set_hidden(sp.detail, !detail);
    lv_obj_set_hidden(sp.edit, loading || !sp.editing);
    if (loading) {
        return;
    }
    for (int i = 0; i < STOCKS_MAX; i++) {
        lv_obj_set_hidden(sp.rows[i].row, i >= n);
        if (i >= n) {
            continue;
        }
        if (sp.editing) {
            render_edit_row(i, n);
        } else {
            render_row(i, &rec->s[i], i == sp.sel, i > 0 && i - 1 == sp.sel);
        }
    }
    bool room = !sp.editing && n < STOCKS_MAX;
    lv_obj_set_hidden(sp.add_row, !room);
    lv_obj_set_pos(sp.add_row, 0, row_y(n) - LIST_Y);
    if (sp.editing) {
        char b[16];
        snprintf(b, sizeof b, "%d of %d", n, STOCKS_MAX);
        put_right(sp.edit_count, lv_obj_get_x(sp.edit_add) - 16, b);
        bool full = n >= STOCKS_MAX;   /* at the limit Add stock is greyed out and does nothing */
        lv_obj_set_style_opa(sp.edit_add, full ? LV_OPA_40 : LV_OPA_COVER, 0);
        lv_obj_set_clickable(sp.edit_add, !full);
    }
    if (detail) {
        bool ext = sp.settings->v.st_ext != 0;
        bool h12 = sp.settings->v.time_fmt == TIME_FMT_12H;
        render_detail(&rec->s[sp.sel], ext, h12);
        if (sp.select_fn != nullptr && strcmp(sp.notified, rec->s[sp.sel].symbol) != 0) {
            snprintf(sp.notified, sizeof sp.notified, "%s", rec->s[sp.sel].symbol);
            sp.select_fn(sp.notified, sp.select_user);
        }
    }
    lv_opa_t opa = state == STALE ? LV_OPA_50 : LV_OPA_COVER;
    lv_obj_set_style_opa(sp.list, opa, 0);
    lv_obj_set_style_opa(sp.detail, opa, 0);
}

void stocks_page_on_select(stocks_select_fn_t fn, void *user)
{
    sp.select_fn = fn;
    sp.select_user = user;
    sp.notified[0] = '\0';
    sp.have_last = false;
}

void stocks_page_select(int index)
{
    if (sp.tile == nullptr || index < 0 || index >= STOCKS_MAX || index == sp.sel) {
        return;
    }
    sp.sel = index;
    sp.have_last = false;   /* the next refresh redraws, with the selection clamped to the list */
}

void stocks_page_refresh(const store_t *store, uint32_t now_ms)
{
    if (sp.tile == nullptr) {
        return;
    }
    static stocks_rec_t rec;
    store_info_t info = {};
    bool have = store_read(store, STORE_STOCKS, &rec, sizeof rec, now_ms, &info);
    state_t state = !have ? LOADING : info.freshness == REC_FRESH && info.src == SRC_LIVE ? LIVE : STALE;
    sp.attention = state == STALE;

    if (sp.editing && shell_page() != PAGE_STOCKS) {   /* swiping away leaves edit mode */
        sp.editing = false;
        sp.have_last = false;
    }
    uint8_t flags = (uint8_t)((sp.settings->v.st_ext != 0) | (sp.settings->v.time_fmt == TIME_FMT_12H) << 1 |
                              sp.editing << 2);
    uint16_t version = have ? info.version : 0;
    if (sp.have_last && sp.last.version == version && sp.last.state == state && sp.last.sel == sp.sel &&
        sp.last.flags == flags) {
        return;
    }
    sp.last.version = version;
    sp.last.state = state;
    sp.last.sel = (int8_t)sp.sel;
    sp.last.flags = flags;
    sp.have_last = true;
    if (!have) {
        memset(&rec, 0, sizeof rec);
    }
    render(&rec, state, have);
}

void stocks_page_edit(bool on)
{
    sp.editing = on;
    request_redraw();
}

void stocks_page_set_search(stock_search_t *search)
{
    stock_add_screen_set_search(search);
}

void stocks_page_open_add(const char *typed)
{
    if (typed != nullptr) {
        stock_add_screen_open_with(typed);
    } else {
        stock_add_screen_open();
    }
}

static void on_added(const char *symbol)
{
    snprintf(sp.want, sizeof sp.want, "%s", symbol);
    sp.editing = false;
    request_redraw();
}

/* The add screen takes the top bar's back arrow and title while it is open. */
static void add_visibility(bool open)
{
    shell_bar_subpage("Add stock", open ? stock_add_screen_back : nullptr);
}

static void on_setting(const char *key, void *user)
{
    (void)user;
    if (strcmp(key, "st.list") == 0) {
        request_redraw();
    }
}

bool stocks_page_attention(void)
{
    return sp.attention;
}

/* The mockup's night tint (linear-gradient(160deg, #0D1020, #151934 58%, #1E1B3D)), drawn straight down
 * like the weather page does. */
static void tint(lv_obj_t *tile)
{
    static lv_grad_dsc_t grad;
    static const lv_color_t stops[3] = {LV_COLOR_MAKE(0x0D, 0x10, 0x20), LV_COLOR_MAKE(0x15, 0x19, 0x34),
                                        LV_COLOR_MAKE(0x1E, 0x1B, 0x3D)};
    static const lv_opa_t opas[3] = {LV_OPA_COVER, LV_OPA_COVER, LV_OPA_COVER};
    static const uint8_t fracs[3] = {0, 148, 255};
    lv_grad_init_stops(&grad, stops, opas, fracs, 3);
    lv_grad_vertical_init(&grad);
    lv_obj_set_style_bg_grad(tile, &grad, 0);
    lv_obj_set_style_bg_opa(tile, LV_OPA_COVER, 0);
}

void stocks_page_build(lv_obj_t *tile, settings_t *settings)
{
    stocks_select_fn_t keep_fn = sp.select_fn;
    void *keep_user = sp.select_user;
    memset(&sp, 0, sizeof sp);
    sp.select_fn = keep_fn;
    sp.select_user = keep_user;
    sp.settings = settings;
    sp.tile = tile;
    lv_obj_set_scrollable(tile, false);
    lv_obj_set_style_pad_all(tile, 0, 0);
    tint(tile);
    sp.root = box(tile, 0, 0, LAYOUT_SCREEN_W, LAYOUT_SCREEN_H);
    sp.rule = fill_box(sp.root, RULE_X, LIST_Y, 1, LIST_H, MIST, 31, 0);
    sp.empty = text(sp.root, FONT_TEXT, DIM, 0, 230, 26);
    lv_obj_set_width(sp.empty, LAYOUT_SCREEN_W);
    lv_obj_set_style_text_align(sp.empty, LV_TEXT_ALIGN_CENTER, 0);
    build_list();
    build_detail();
    build_edit_panel();
    lv_obj_set_hidden(sp.edit, true);
    sp.add_screen = stock_add_screen_build(tile, settings, on_added, add_visibility);
    tint(sp.add_screen);
    settings_subscribe(settings, on_setting, nullptr);
    lv_label_set_text(sp.empty, "Loading");
    lv_obj_set_hidden(sp.list, true);
    lv_obj_set_hidden(sp.rule, true);
    lv_obj_set_hidden(sp.detail, true);
}
