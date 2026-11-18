#include "flights_page.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "src/misc/cache/instance/lv_image_cache.h"

#include "flights/flights.h"
#include "layout.h"
#include "pages.h"
#include "shell.h"
#include "stocks_style.h"
#include "theme.h"

/* Every number below is measured from docs/mockups/flights.html (screens 1 to 6, 1280 x 452 with the 40 px bar
 * included). Colours are the mockup's own, shared with the Stocks page (stocks_style.h). */

constexpr int RADAR_X = 36;              /* the radar's 380 px box */
constexpr int RADAR_Y = 54;
constexpr int RADAR_BOX = 380;
constexpr int CX = 190;                  /* its centre, inside the box */
constexpr int CY = 190;
constexpr int R = 184;                   /* the outer ring, FLIGHT_RADIUS_NM */
constexpr int RULE_X = 436;              /* the vertical rule between the radar and the right side */
constexpr int PANEL_X = 473;             /* the right side's content, 771 wide, to x 1244 */
constexpr int PANEL_W = 771;
constexpr int TOP = 46;                  /* the bar's 40 px plus the page's 6 px */
constexpr int LIST_H = 388;              /* six rows */
constexpr int ROW_N = 3;
constexpr int ROW_D = 194;               /* rows are 64.667 px: y = i * ROW_D / ROW_N */
constexpr int ROW_W = PANEL_W - 18;      /* the scroll bar sits beside the rows */
constexpr int TAP_R = 30;                /* a radar tap picks the plane nearest to it, within this many pixels */
constexpr int PLANE_BOX = 48;
constexpr int STAT_RULE_Y = 345;
constexpr lv_opa_t SHADOW = 115;         /* a stale radar, .45 */

typedef struct {
    lv_obj_t *row, *rule, *call, *from, *chev, *to, *none, *airline, *emg, *alt, *sub;
} list_row_t;

typedef struct {
    lv_obj_t *label, *value, *unit, *sub, *arrow;
} stat_t;

typedef enum : uint8_t { LOADING, LIVE, STALE } state_t;

/* The radar's map, set once by the app and kept apart from `fp`, which the build clears. */
static flights_map_t   *g_map;
static const uint16_t  *g_map_image;
static lv_image_dsc_t   g_map_dsc;

/* Text with a dark outline so it reads on the map: four dark copies behind the bright one. */
typedef struct {
    lv_obj_t *l[5];
} olabel_t;

#define EDGE lv_color_hex(0x0D1020)   /* the page's dark: the outline of the radar's labels and rings */

static struct {
    lv_obj_t     *tile, *root;
    /* radar */
    lv_obj_t     *radar;
    struct {
        lv_obj_t *box, *ring, *img, *dot;
    } pl[FLIGHTS_MAX];
    lv_obj_t     *call_label;
    lv_obj_t     *map_box, *map_img;
    olabel_t      north, ring_in, ring_out, credit;
    bool          map_on;
    uint32_t      map_version;
    settings_t   *settings;
    /* right side */
    lv_obj_t     *rule;
    lv_obj_t     *list;
    list_row_t    rows[FLIGHTS_MAX];
    lv_obj_t     *empty, *empty_icon, *empty_title, *empty_sub;
    lv_obj_t     *card, *hd, *bk, *al, *emg, *ty1, *ty2, *big, *gone, *gone_text, *route, *route_none;
    lv_obj_t     *r_from, *r_from_city, *r_chev, *r_to, *r_to_city, *stats_rule;
    stat_t        st[4];
    lv_obj_t     *stats;
    /* data and selection */
    flights_rec_t rec;
    char          sel_call[FLIGHT_CALL_MAX];   /* the selected callsign; empty = the list shows */
    flight_t      last;                        /* the selected plane as last seen, kept for the card when it leaves */
    bool          last_valid;
    bool          attention;
    uint32_t      seen_ms;                     /* when the selected plane was last in the record */
    struct {
        uint16_t version;
        uint8_t  state;
        uint32_t clock_key;                    /* changes when the "updated" or "last seen" age text does */
        uint32_t sel_hash;
        int32_t  units;
        uint32_t map_version;
        bool     map_on;
    } last_draw;
    bool          have_draw;
} fp;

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

static lv_obj_t *circle(lv_obj_t *parent, int x, int y, int d, lv_color_t border, lv_opa_t border_opa, int bw, lv_color_t fill,
                        lv_opa_t fill_opa)
{
    lv_obj_t *o = fill_box(parent, x, y, d, d, fill, fill_opa, LV_RADIUS_CIRCLE);
    lv_obj_set_style_border_width(o, bw, 0);
    lv_obj_set_style_border_color(o, border, 0);
    lv_obj_set_style_border_opa(o, border_opa, 0);
    return o;
}

/* A label whose line box is centred on the mockup's text box (top `y`, height `h`). */
static lv_obj_t *text(lv_obj_t *parent, const lv_font_t *font, lv_color_t color, int x, int y, int h)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_label_set_text(l, "");
    lv_obj_set_pos(l, x, y + (h - (int)lv_font_get_line_height(font)) / 2);
    return l;
}

static lv_obj_t *icon(lv_obj_t *parent, icon_t id, int px, lv_color_t color)
{
    lv_obj_t *img = lv_image_create(parent);
    lv_image_set_src(img, (px == 24 ? icons_24 : icons_20)[id]);
    lv_obj_set_style_image_recolor(img, color, 0);
    lv_obj_set_style_image_recolor_opa(img, LV_OPA_COVER, 0);
    return img;
}

/* A flex row or column that sizes itself to its content, for text that is placed by what it holds. */
static lv_obj_t *flex(lv_obj_t *parent, bool row, int gap)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_clickable(o, false);
    lv_obj_set_scrollable(o, false);
    lv_obj_set_size(o, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(o, row ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(o, LV_FLEX_ALIGN_START, row ? LV_FLEX_ALIGN_CENTER : LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    if (row) {
        lv_obj_set_style_pad_column(o, gap, 0);
    } else {
        lv_obj_set_style_pad_row(o, gap, 0);
    }
    return o;
}

static lv_obj_t *flex_label(lv_obj_t *parent, const lv_font_t *font, lv_color_t color)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_label_set_text(l, "");
    return l;
}

/* A label that ends at `right`. */
static void put_right(lv_obj_t *label, int right, const char *s)
{
    lv_label_set_text(label, s);
    lv_obj_update_layout(label);
    lv_obj_set_x(label, right - lv_obj_get_width(label));
}

static void ol_init(olabel_t *o, lv_obj_t *parent, const lv_font_t *font, lv_color_t color, int y, int h)
{
    for (int k = 0; k < 4; k++) {
        o->l[k] = text(parent, font, EDGE, 0, y + (k < 2 ? -2 : 2), h);
        lv_obj_set_style_text_opa(o->l[k], 217, 0);   /* .85 */
    }
    o->l[4] = text(parent, font, color, 0, y, h);
}

/* Sets the text and puts it with its left edge (anchor 0), middle (1) or right edge (2) at `x`. */
static void ol_put(olabel_t *o, const char *s, int x, int anchor)
{
    for (int k = 0; k < 5; k++) {
        lv_label_set_text(o->l[k], s);
    }
    lv_obj_update_layout(o->l[4]);
    int w = lv_obj_get_width(o->l[4]);
    int left = anchor == 0 ? x : anchor == 1 ? x - w / 2 : x - w;
    for (int k = 0; k < 4; k++) {
        lv_obj_set_x(o->l[k], left + (k % 2 == 0 ? -2 : 2));
    }
    lv_obj_set_x(o->l[4], left);
}

/* A small unit label after a value label, on the same baseline. */
static void put_unit(lv_obj_t *value, lv_obj_t *unit, const char *s)
{
    lv_label_set_text(unit, s);
    lv_obj_update_layout(value);
    lv_obj_update_layout(unit);
    const lv_font_t *fv = lv_obj_get_style_text_font(value, 0), *fu = lv_obj_get_style_text_font(unit, 0);
    int base_v = lv_obj_get_y(value) + (int)lv_font_get_line_height(fv) - fv->base_line;
    lv_obj_set_pos(unit, lv_obj_get_x(value) + lv_obj_get_width(value) + 4,
                   base_v - ((int)lv_font_get_line_height(fu) - fu->base_line));
}

static uint32_t hash_str(const char *s)
{
    uint32_t h = 2166136261u;
    for (; *s; s++) {
        h = (h ^ (uint8_t)*s) * 16777619u;
    }
    return h;
}

static int find(const flights_rec_t *rec, const char *call)
{
    if (call[0] == '\0') {
        return -1;
    }
    for (int i = 0; i < rec->count && i < FLIGHTS_MAX; i++) {
        if (strcmp(rec->f[i].callsign, call) == 0) {
            return i;
        }
    }
    return -1;
}

static void request_redraw(void)
{
    fp.have_draw = false;
}

static void select_call(const char *call)
{
    if (strcmp(call, fp.sel_call) != 0) {
        fp.last_valid = false;
    }
    snprintf(fp.sel_call, sizeof fp.sel_call, "%s", call);
    request_redraw();
}

/* ---- events ---- */

static void row_event(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i < fp.rec.count) {
        select_call(fp.rec.f[i].callsign);
    }
}

static void back_event(lv_event_t *e)
{
    (void)e;
    select_call("");
}

/* A tap on the radar picks the plane nearest to it, within TAP_R; empty radar does nothing. */
static void radar_event(lv_event_t *e)
{
    (void)e;
    lv_indev_t *indev = lv_indev_active();
    if (indev == nullptr) {
        return;
    }
    lv_point_t p;
    lv_indev_get_point(indev, &p);
    lv_area_t a;
    lv_obj_get_coords(fp.radar, &a);
    int best = -1;
    long best_d2 = (long)TAP_R * TAP_R + 1;
    for (int i = 0; i < fp.rec.count && i < FLIGHTS_MAX; i++) {
        const flight_t *f = &fp.rec.f[i];
        double r = (double)f->dist_dnm / 10.0 / (fp.rec.radius_nm ? fp.rec.radius_nm : FLIGHT_RADIUS_NM) * R;
        double b = f->bearing * 3.14159265358979 / 180.0;
        long dx = (long)(a.x1 + CX + r * sin(b)) - p.x, dy = (long)(a.y1 + CY - r * cos(b)) - p.y;
        if (dx * dx + dy * dy < best_d2) {
            best_d2 = dx * dx + dy * dy;
            best = i;
        }
    }
    if (best >= 0) {
        select_call(fp.rec.f[best].callsign);
    }
}

/* ---- build: radar ---- */

static void build_radar(void)
{
    fp.radar = box(fp.root, RADAR_X, RADAR_Y, RADAR_BOX, RADAR_BOX);
    lv_obj_set_clickable(fp.radar, true);
    lv_obj_add_event_cb(fp.radar, radar_event, LV_EVENT_CLICKED, nullptr);

    /* the map: a circle of the radar's radius, with the picture clipped to it; hidden until there is one */
    fp.map_box = box(fp.radar, CX - R, CY - R, 2 * R, 2 * R);
    lv_obj_set_style_radius(fp.map_box, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_clip_corner(fp.map_box, true, 0);
    fp.map_img = lv_image_create(fp.map_box);
    lv_obj_set_pos(fp.map_img, -(CX - R), -(CY - R));
    lv_obj_set_hidden(fp.map_box, true);

    /* two rings, at the full and the half radius: a thin white line over a dark one, so each reads on land and on water */
    (void)circle(fp.radar, CX - R, CY - R, 2 * R, EDGE, 115, 4, EDGE, LV_OPA_TRANSP);
    (void)circle(fp.radar, CX - R / 2, CY - R / 2, R, EDGE, 115, 4, EDGE, LV_OPA_TRANSP);
    (void)circle(fp.radar, CX - R, CY - R, 2 * R, MIST, 204, 2, MIST, LV_OPA_TRANSP);
    (void)circle(fp.radar, CX - R / 2, CY - R / 2, R, MIST, 204, 2, MIST, LV_OPA_TRANSP);
    ol_init(&fp.north, fp.radar, FONT_LABEL, MIST, 11, 20);
    ol_put(&fp.north, "N", CX, 1);
    ol_init(&fp.ring_in, fp.radar, FONT_LABEL, MIST, 112, 20);    /* the labels sit up and to the right, off the vertical axis */
    ol_init(&fp.ring_out, fp.radar, FONT_LABEL, MIST, 79, 20);
    ol_init(&fp.credit, fp.radar, FONT_LABEL, MIST, 329, 20);
    ol_put(&fp.credit, "(c) OpenStreetMap", CX, 1);
    for (int k = 0; k < 5; k++) {
        lv_obj_set_hidden(fp.credit.l[k], true);   /* shown with the map */
    }

    /* home: a ring with a dot */
    (void)circle(fp.radar, CX - 10, CY - 10, 20, MIST, 217, 2, MIST, LV_OPA_TRANSP);
    (void)fill_box(fp.radar, CX - 4, CY - 4, 9, 9, MIST, LV_OPA_COVER, LV_RADIUS_CIRCLE);

    /* the planes: a rotated arrow, or a dot when the heading is unknown, and the ring of the selected one */
    for (int i = 0; i < FLIGHTS_MAX; i++) {
        fp.pl[i].box = box(fp.radar, 0, 0, PLANE_BOX, PLANE_BOX);
        fp.pl[i].ring = circle(fp.pl[i].box, 5, 5, 38, COL_COOL, LV_OPA_COVER, 2, COL_COOL, 26);
        fp.pl[i].img = icon(fp.pl[i].box, ICON_PLANE, 24, MIST);
        lv_obj_set_pos(fp.pl[i].img, 12, 12);
        lv_image_set_pivot(fp.pl[i].img, 12, 12);
        fp.pl[i].dot = fill_box(fp.pl[i].box, 18, 18, 12, 12, MIST, LV_OPA_COVER, LV_RADIUS_CIRCLE);
        lv_obj_set_hidden(fp.pl[i].box, true);
    }
    fp.call_label = text(fp.root, FONT_LABEL, MIST, 0, 0, 20);
    lv_obj_set_hidden(fp.call_label, true);
}

/* ---- build: list ---- */

static int row_y(int i)
{
    return i * ROW_D / ROW_N;
}

static void build_list(void)
{
    fp.list = box(fp.root, PANEL_X, TOP, PANEL_W, LIST_H);
    lv_obj_set_scrollable(fp.list, true);
    lv_obj_set_scroll_dir(fp.list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(fp.list, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_bg_color(fp.list, MIST, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(fp.list, 71, LV_PART_SCROLLBAR);
    lv_obj_set_style_width(fp.list, 4, LV_PART_SCROLLBAR);
    lv_obj_set_style_radius(fp.list, 2, LV_PART_SCROLLBAR);
    for (int i = 0; i < FLIGHTS_MAX; i++) {
        list_row_t *r = &fp.rows[i];
        int top = row_y(i), h = row_y(i + 1) - row_y(i);
        r->row = fill_box(fp.list, 0, top, ROW_W, h, SELECT, LV_OPA_TRANSP, 8);
        lv_obj_set_style_bg_opa(r->row, 23, LV_STATE_PRESSED);   /* .09 */
        lv_obj_set_clickable(r->row, true);
        lv_obj_add_event_cb(r->row, row_event, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        r->rule = fill_box(r->row, 0, 0, ROW_W, 1, MIST, 31, 0);
        lv_obj_set_hidden(r->rule, i == 0);
        r->call = text(r->row, FONT_VALUE, MIST, 16, 0, h);
        /* columns from the row's left: callsign 16, route 174, altitude and speed end at 743 */
        r->from = text(r->row, FONT_TEXT, MIST, 174, 7, 28);
        r->chev = icon(r->row, ICON_CHEV, 24, DIM);
        r->to = text(r->row, FONT_TEXT, MIST, 174, 7, 28);
        r->none = text(r->row, FONT_TEXT, DIM, 174, 7, 28);
        r->airline = text(r->row, FONT_LABEL, DIM, 174, 35, 23);
        r->emg = text(r->row, FONT_LABEL, COL_HOT, 174, 35, 23);   /* the emergency squawk, after the airline */
        lv_obj_set_hidden(r->emg, true);
        r->alt = text(r->row, FONT_TEXT, MIST, 0, 7, 28);
        r->sub = text(r->row, FONT_LABEL, DIM, 0, 35, 23);
        lv_obj_set_hidden(r->row, true);
    }
}

/* ---- build: card ---- */

static void build_card(void)
{
    fp.card = box(fp.root, 0, 0, LAYOUT_SCREEN_W, LAYOUT_SCREEN_H);

    /* the back arrow, then the airline and what the aircraft is, on one line */
    fp.hd = flex(fp.card, true, 10);
    lv_obj_set_pos(fp.hd, PANEL_X - 12, 48);
    fp.bk = box(fp.hd, 0, 0, 46, 46);
    lv_obj_set_clickable(fp.bk, true);
    lv_obj_add_event_cb(fp.bk, back_event, LV_EVENT_CLICKED, nullptr);
    lv_obj_center(icon(fp.bk, ICON_BACK, 24, MIST));
    fp.al = flex_label(fp.hd, FONT_TEXT, MIST);
    fp.emg = flex_label(fp.hd, FONT_TEXT, COL_HOT);   /* the emergency squawk, right after the airline */
    fp.ty1 = flex_label(fp.hd, FONT_LABEL, DIM);
    fp.ty2 = flex_label(fp.hd, FONT_LABEL, DIM);

    fp.big = text(fp.card, FONT_HERO, MIST, PANEL_X, 94, 106);

    /* amber note while the plane is out of range */
    fp.gone = flex(fp.card, true, 10);
    lv_obj_set_pos(fp.gone, PANEL_X, 204);
    (void)icon(fp.gone, ICON_INFO, 24, COL_WARN);
    fp.gone_text = flex_label(fp.gone, FONT_TEXT, COL_WARN);

    /* route: airport and city, a chevron, airport and city */
    fp.route = flex(fp.card, true, 20);
    lv_obj_set_pos(fp.route, PANEL_X, 214);
    lv_obj_t *a = flex(fp.route, false, 0);
    fp.r_from = flex_label(a, FONT_VALUE, MIST);
    fp.r_from_city = flex_label(a, FONT_LABEL, DIM);
    fp.r_chev = icon(fp.route, ICON_CHEV, 24, DIM);
    lv_obj_t *b = flex(fp.route, false, 0);
    fp.r_to = flex_label(b, FONT_VALUE, MIST);
    fp.r_to_city = flex_label(b, FONT_LABEL, DIM);
    fp.route_none = text(fp.card, FONT_TEXT, DIM, PANEL_X, 232, 28);

    /* four facts along the bottom */
    fp.stats_rule = fill_box(fp.card, PANEL_X, STAT_RULE_Y, PANEL_W, 1, MIST, 20, 0);
    fp.stats = box(fp.card, PANEL_X, STAT_RULE_Y + 1, PANEL_W, 100);
    static const char *const LABELS[4] = {"Altitude", "Speed", "Heading", "Distance"};
    for (int i = 0; i < 4; i++) {
        int x = i * (PANEL_W + 20) / 4;
        stat_t *s = &fp.st[i];
        s->label = text(fp.stats, FONT_LABEL, DIM, x, 12, 24);
        lv_label_set_text(s->label, LABELS[i]);
        s->value = text(fp.stats, FONT_VALUE, MIST, x, 38, 34);
        s->unit = text(fp.stats, FONT_LABEL, DIM, x, 38, 24);
        s->arrow = icon(fp.stats, ICON_AUP, 20, DIM);
        lv_obj_set_pos(s->arrow, x, 76);
        s->sub = text(fp.stats, FONT_LABEL, DIM, x, 74, 24);
    }
    lv_obj_set_hidden(fp.card, true);
}

/* ---- build: empty ---- */

static void build_empty(void)
{
    constexpr int CENTER_X = PANEL_X + PANEL_W / 2;
    fp.empty = box(fp.root, 0, 0, LAYOUT_SCREEN_W, LAYOUT_SCREEN_H);
    fp.empty_icon = lv_image_create(fp.empty);
    lv_image_set_src(fp.empty_icon, &icon_plane_48);
    lv_obj_set_style_image_recolor(fp.empty_icon, DIM, 0);
    lv_obj_set_style_image_recolor_opa(fp.empty_icon, LV_OPA_COVER, 0);
    lv_obj_set_pos(fp.empty_icon, CENTER_X - 24, 160);
    fp.empty_title = text(fp.empty, FONT_DATE, MIST, 0, 220, 36);   /* the 30 px font that has lower case letters */
    fp.empty_sub = text(fp.empty, FONT_LABEL, DIM, 0, 262, 24);
    lv_obj_set_hidden(fp.empty, true);
}

/* ---- render ---- */

static void place_plane(int i, const flight_t *f, bool selected)
{
    double r = (double)f->dist_dnm / 10.0 / (fp.rec.radius_nm ? fp.rec.radius_nm : FLIGHT_RADIUS_NM) * R;
    if (r > R) {
        r = R;
    }
    double b = f->bearing * 3.14159265358979 / 180.0;
    int cx = CX + (int)lround(r * sin(b)), cy = CY - (int)lround(r * cos(b));
    bool emergency = flight_emergency(f);
    lv_color_t col = emergency ? COL_HOT : selected ? COL_COOL : MIST;
    lv_opa_t opa = selected || emergency ? LV_OPA_COVER : 242;   /* .95 */
    lv_obj_set_pos(fp.pl[i].box, cx - PLANE_BOX / 2, cy - PLANE_BOX / 2);
    lv_obj_set_hidden(fp.pl[i].ring, !selected);
    bool known = f->heading >= 0;
    lv_obj_set_hidden(fp.pl[i].img, !known);
    lv_obj_set_hidden(fp.pl[i].dot, known);
    if (known) {
        lv_image_set_rotation(fp.pl[i].img, f->heading * 10);
        lv_obj_set_style_image_recolor(fp.pl[i].img, col, 0);
        lv_obj_set_style_image_opa(fp.pl[i].img, opa, 0);
    } else {
        lv_obj_set_style_bg_color(fp.pl[i].dot, col, 0);
        lv_obj_set_style_bg_opa(fp.pl[i].dot, opa, 0);
    }
    lv_obj_set_hidden(fp.pl[i].box, false);
}

/* The map and its credit follow the map job: shown when the picture is of this place and radius. */
static void render_map(void)
{
    bool on = g_map != nullptr && g_map_image != nullptr && flights_map_current(g_map);
    uint32_t version = on ? flights_map_version(g_map) : 0;
    if (on && (version != fp.map_version || !fp.map_on)) {
        g_map_dsc = (lv_image_dsc_t){.header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565, .w = FMAP_SIZE,
                                                .h = FMAP_SIZE, .stride = FMAP_SIZE * 2},
                                     .data_size = (uint32_t)(FMAP_IMAGE_PX * 2), .data = (const uint8_t *)g_map_image};
        lv_image_cache_drop(&g_map_dsc);
        lv_image_set_src(fp.map_img, &g_map_dsc);
        lv_obj_invalidate(fp.map_img);
    }
    fp.map_on = on;
    fp.map_version = version;
    lv_obj_set_hidden(fp.map_box, !on);
    for (int k = 0; k < 5; k++) {
        lv_obj_set_hidden(fp.credit.l[k], !on);
    }
}

static void render_radar(const flights_rec_t *rec, int sel, state_t st)
{
    render_map();
    for (int i = 0; i < FLIGHTS_MAX; i++) {
        if (i < rec->count) {
            place_plane(i, &rec->f[i], i == sel);
        } else {
            lv_obj_set_hidden(fp.pl[i].box, true);
        }
    }
    /* the selected plane's callsign sits above it */
    if (sel >= 0) {
        const flight_t *f = &rec->f[sel];
        double r = (double)f->dist_dnm / 10.0 / (rec->radius_nm ? rec->radius_nm : FLIGHT_RADIUS_NM) * R;
        double b = f->bearing * 3.14159265358979 / 180.0;
        int cx = RADAR_X + CX + (int)lround(r * sin(b)), cy = RADAR_Y + CY - (int)lround(r * cos(b));
        lv_label_set_text(fp.call_label, f->callsign);
        lv_obj_update_layout(fp.call_label);
        int w = lv_obj_get_width(fp.call_label), top = cy - 46;
        /* above the plane, unless that lands on the home marker: then below it */
        int hx = RADAR_X + CX, hy = RADAR_Y + CY;
        if (abs(cx - hx) < w / 2 + 16 && top < hy + 16 && top + 24 > hy - 16) {
            top = cy + 26;
        }
        lv_obj_set_pos(fp.call_label, cx - w / 2, top);
        lv_obj_set_hidden(fp.call_label, false);
    } else {
        lv_obj_set_hidden(fp.call_label, true);
    }
    char ring[8], outer[8];
    int radius_nm = rec->radius_nm ? rec->radius_nm : FLIGHT_RADIUS_NM;
    flights_fmt_ring(ring, sizeof ring, radius_nm, fp.settings->v.fl_units);
    flights_fmt_outer(outer, sizeof outer, radius_nm, fp.settings->v.fl_units);
    ol_put(&fp.ring_in, ring, 259, 0);
    ol_put(&fp.ring_out, outer, 310, 2);
    lv_obj_set_style_opa(fp.radar, st == STALE ? SHADOW : LV_OPA_COVER, 0);
    lv_obj_set_style_opa(fp.call_label, st == STALE ? SHADOW : LV_OPA_COVER, 0);
}

static void render_list(const flights_rec_t *rec)
{
    for (int i = 0; i < FLIGHTS_MAX; i++) {
        list_row_t *r = &fp.rows[i];
        if (i >= rec->count) {
            lv_obj_set_hidden(r->row, true);
            continue;
        }
        const flight_t *f = &rec->f[i];
        char buf[32], num[16];
        lv_obj_set_hidden(r->row, false);
        lv_label_set_text(r->call, f->callsign);
        if (flight_has_route(f)) {
            lv_label_set_text(r->from, f->from);
            lv_label_set_text(r->to, f->to);
            lv_obj_update_layout(r->from);
            lv_obj_set_pos(r->chev, 174 + lv_obj_get_width(r->from) + 8, 7 + 2);
            lv_obj_set_x(r->to, 174 + lv_obj_get_width(r->from) + 8 + 24 + 8);
            lv_obj_set_hidden(r->from, false);
            lv_obj_set_hidden(r->chev, false);
            lv_obj_set_hidden(r->to, false);
            lv_obj_set_hidden(r->none, true);
        } else {
            lv_label_set_text(r->none, "Route unknown");
            lv_obj_set_hidden(r->from, true);
            lv_obj_set_hidden(r->chev, true);
            lv_obj_set_hidden(r->to, true);
            lv_obj_set_hidden(r->none, false);
        }
        lv_label_set_text(r->airline, f->airline);
        if (flight_emergency(f)) {
            char code[8];
            snprintf(code, sizeof code, "%u", (unsigned)f->squawk);
            lv_label_set_text(r->emg, code);
            lv_obj_update_layout(r->airline);
            lv_obj_set_x(r->emg, 174 + lv_obj_get_width(r->airline) + 8);
        }
        lv_obj_set_hidden(r->emg, !flight_emergency(f));
        int u = fp.settings->v.fl_units;
        flights_fmt_alt_u(num, sizeof num, f->alt_ft, u);
        snprintf(buf, sizeof buf, "%s %s", num, flights_unit_alt(u));
        put_right(r->alt, ROW_W - 10, buf);
        char speed[16], dist[16];
        flights_fmt_speed_u(speed, sizeof speed, f->speed_kt, u);
        flights_fmt_dist_u(dist, sizeof dist, f->dist_dnm, u);
        snprintf(buf, sizeof buf, "%s %s   %s %s", speed, flights_unit_speed(u), dist, flights_unit_dist(u));
        put_right(r->sub, ROW_W - 10, buf);
    }
}

/* "12 s" under a minute, else "3 min". */
static void fmt_age(char *buf, size_t cap, uint32_t ms)
{
    if (ms >= 60'000) {
        snprintf(buf, cap, "%u min", (unsigned)(ms / 60'000));
    } else {
        snprintf(buf, cap, "%u s", (unsigned)(ms / 1000));
    }
}

static void render_card(const flight_t *f, bool gone, uint32_t now_ms)
{
    char buf[40], num[16];
    int u = fp.settings->v.fl_units;
    lv_label_set_text(fp.al, f->airline);
    if (flight_emergency(f)) {
        snprintf(buf, sizeof buf, "%u", (unsigned)f->squawk);
        lv_label_set_text(fp.emg, buf);
    }
    lv_obj_set_hidden(fp.emg, !flight_emergency(f));
    lv_label_set_text(fp.ty1, f->type);
    lv_label_set_text(fp.ty2, f->reg);
    lv_label_set_text(fp.big, f->callsign);

    lv_obj_set_hidden(fp.gone, !gone);
    if (gone) {
        fmt_age(num, sizeof num, now_ms - fp.seen_ms);
        snprintf(buf, sizeof buf, "Left range, last seen %s ago", num);
        lv_label_set_text(fp.gone_text, buf);
    }
    bool route = flight_has_route(f);
    int route_y = gone ? 250 : 214;
    lv_obj_set_hidden(fp.route, !route);
    lv_obj_set_hidden(fp.route_none, route);
    if (route) {
        lv_label_set_text(fp.r_from, f->from);
        lv_label_set_text(fp.r_from_city, f->from_city);
        lv_label_set_text(fp.r_to, f->to);
        lv_label_set_text(fp.r_to_city, f->to_city);
        lv_obj_set_y(fp.route, route_y);
    } else {
        lv_label_set_text(fp.route_none, "Route unknown");
        lv_obj_set_y(fp.route_none, route_y + 18);
    }

    /* altitude, with the climb rate under it */
    flights_fmt_alt_u(num, sizeof num, f->alt_ft, u);
    lv_label_set_text(fp.st[0].value, num);
    put_unit(fp.st[0].value, fp.st[0].unit, flights_unit_alt(u));
    if (f->vrate_fpm != 0) {
        flights_fmt_vrate_u(num, sizeof num, f->vrate_fpm, u);
        snprintf(buf, sizeof buf, "%s %s", num, flights_unit_vrate(u));
        lv_image_set_src(fp.st[0].arrow, icons_20[f->vrate_fpm > 0 ? ICON_AUP : ICON_ADN]);
        lv_obj_set_hidden(fp.st[0].arrow, false);
        lv_label_set_text(fp.st[0].sub, buf);
        lv_obj_set_x(fp.st[0].sub, lv_obj_get_x(fp.st[0].arrow) + 24);
    } else {
        lv_obj_set_hidden(fp.st[0].arrow, true);
        lv_label_set_text(fp.st[0].sub, "level");
        lv_obj_set_x(fp.st[0].sub, lv_obj_get_x(fp.st[0].arrow));
    }
    /* speed */
    flights_fmt_speed_u(num, sizeof num, f->speed_kt, u);
    lv_label_set_text(fp.st[1].value, num);
    put_unit(fp.st[1].value, fp.st[1].unit, flights_unit_speed(u));
    lv_obj_set_hidden(fp.st[1].arrow, true);
    lv_label_set_text(fp.st[1].sub, "");
    /* heading */
    if (f->heading >= 0) {
        flights_fmt_heading(num, sizeof num, f->heading);
        snprintf(buf, sizeof buf, "%s\xC2\xB0", num);
        lv_label_set_text(fp.st[2].value, buf);
        lv_label_set_text(fp.st[2].sub, flights_compass(f->heading));
    } else {
        lv_label_set_text(fp.st[2].value, "-");
        lv_label_set_text(fp.st[2].sub, "no heading");
    }
    lv_label_set_text(fp.st[2].unit, "");
    lv_obj_set_hidden(fp.st[2].arrow, true);
    /* distance and where it lies */
    flights_fmt_dist_u(num, sizeof num, f->dist_dnm, u);
    lv_label_set_text(fp.st[3].value, num);
    put_unit(fp.st[3].value, fp.st[3].unit, flights_unit_dist(u));
    snprintf(buf, sizeof buf, "%s of home", flights_compass(f->bearing));
    lv_label_set_text(fp.st[3].sub, buf);
    lv_obj_set_hidden(fp.st[3].arrow, true);
    for (int i = 1; i < 4; i++) {
        lv_obj_set_x(fp.st[i].sub, lv_obj_get_x(fp.st[i].label));
    }
    /* what the plane's last values were, dimmed, once it is out of range */
    lv_opa_t dim = gone ? 102 : LV_OPA_COVER;   /* .4 */
    lv_obj_set_style_opa(fp.big, dim, 0);
    lv_obj_set_style_opa(fp.route, dim, 0);
    lv_obj_set_style_opa(fp.route_none, dim, 0);
    lv_obj_set_style_opa(fp.stats, dim, 0);
}

static void render(const flights_rec_t *rec, state_t st, bool have, const store_info_t *info, uint32_t now_ms)
{
    int sel = find(rec, fp.sel_call);
    if (sel >= 0) {
        fp.last = rec->f[sel];
        fp.last_valid = true;
        fp.seen_ms = now_ms;
    }
    bool gone = fp.sel_call[0] != '\0' && sel < 0 && fp.last_valid && strcmp(fp.last.callsign, fp.sel_call) == 0;
    bool card = sel >= 0 || gone;

    render_radar(rec, sel, st);

    char note[40] = "";
    bool warn = false;
    if (have) {
        if (st == STALE) {
            char age[16];
            fmt_age(age, sizeof age, info->age_ms);
            snprintf(note, sizeof note, "Updated %s ago", age);
            warn = true;
        } else {
            snprintf(note, sizeof note, "%u in range", (unsigned)rec->count);
        }
    }
    shell_bar_note(PAGE_FLIGHTS, note, warn);

    lv_obj_set_hidden(fp.card, !card);
    if (card) {
        render_card(sel >= 0 ? &rec->f[sel] : &fp.last, gone, now_ms);
    }
    bool empty = !card && (!have || rec->count == 0);
    lv_obj_set_hidden(fp.empty, !empty);
    if (empty) {
        const char *title = have ? "No aircraft in range" : "Looking for aircraft";
        lv_label_set_text(fp.empty_title, title);
        lv_obj_update_layout(fp.empty_title);
        lv_obj_set_x(fp.empty_title, PANEL_X + PANEL_W / 2 - lv_obj_get_width(fp.empty_title) / 2);
        char sub[40] = "";
        if (have) {
            char radius[16];
            flights_fmt_radius(radius, sizeof radius, rec->radius_nm ? rec->radius_nm : FLIGHT_RADIUS_NM, fp.settings->v.fl_units);
            snprintf(sub, sizeof sub, "Looking within %s of home", radius);
        }
        lv_label_set_text(fp.empty_sub, sub);
        lv_obj_update_layout(fp.empty_sub);
        lv_obj_set_x(fp.empty_sub, PANEL_X + PANEL_W / 2 - lv_obj_get_width(fp.empty_sub) / 2);
    }
    bool list = !card && !empty;
    lv_obj_set_hidden(fp.list, !list);
    if (list) {
        render_list(rec);
    }
}

void flights_page_refresh(const store_t *store, uint32_t now_ms)
{
    if (fp.tile == nullptr) {
        return;
    }
    static flights_rec_t rec;
    store_info_t info = {};
    bool have = store_read(store, STORE_FLIGHTS, &rec, sizeof rec, now_ms, &info);
    state_t st = !have ? LOADING : info.freshness == REC_FRESH && info.src == SRC_LIVE ? LIVE : STALE;
    fp.attention = st == STALE;

    uint16_t version = have ? info.version : 0;
    /* the age text changes every second under a minute and every minute after; the "last seen" text likewise */
    uint32_t clock_key = 0;
    if (st == STALE) {
        clock_key = info.age_ms >= 60'000 ? 1000 + info.age_ms / 60'000 : info.age_ms / 1000;
    }
    if (fp.sel_call[0] != '\0' && fp.last_valid && find(&rec, fp.sel_call) < 0) {
        uint32_t gone_ms = now_ms - fp.seen_ms;
        clock_key += 100'000 * (gone_ms >= 60'000 ? 1000 + gone_ms / 60'000 : gone_ms / 1000);
    }
    uint32_t sel_hash = hash_str(fp.sel_call);
    bool map_on = g_map != nullptr && flights_map_current(g_map);
    uint32_t map_version = map_on ? flights_map_version(g_map) : 0;
    if (fp.have_draw && fp.last_draw.version == version && fp.last_draw.state == st && fp.last_draw.sel_hash == sel_hash &&
        fp.last_draw.clock_key == clock_key && fp.last_draw.units == fp.settings->v.fl_units &&
        fp.last_draw.map_on == map_on && fp.last_draw.map_version == map_version) {
        return;
    }
    fp.last_draw.version = version;
    fp.last_draw.state = st;
    fp.last_draw.sel_hash = sel_hash;
    fp.last_draw.clock_key = clock_key;
    fp.last_draw.units = fp.settings->v.fl_units;
    fp.last_draw.map_on = map_on;
    fp.last_draw.map_version = map_version;
    fp.have_draw = true;
    if (!have) {
        memset(&rec, 0, sizeof rec);
    }
    fp.rec = rec;
    render(&rec, st, have, &info, now_ms);
}

void flights_page_set_map(flights_map_t *map, const uint16_t *image)
{
    g_map = map;
    g_map_image = image;
    request_redraw();
}

void flights_page_select(const char *callsign)
{
    select_call(callsign != nullptr ? callsign : "");
}

bool flights_page_attention(void)
{
    return fp.attention;
}

/* The mockup's night tint (linear-gradient(160deg, #0D1020, #151934 58%, #1E1B3D)), drawn straight down. */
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

void flights_page_build(lv_obj_t *tile, settings_t *settings)
{
    memset(&fp, 0, sizeof fp);
    fp.settings = settings;
    fp.tile = tile;
    lv_obj_set_scrollable(tile, false);
    lv_obj_set_style_pad_all(tile, 0, 0);
    tint(tile);
    fp.root = box(tile, 0, 0, LAYOUT_SCREEN_W, LAYOUT_SCREEN_H);
    fp.rule = fill_box(fp.root, RULE_X, TOP, 1, LAYOUT_SCREEN_H - TOP - LAYOUT_EDGE, MIST, 31, 0);
    build_radar();
    build_list();
    build_card();
    build_empty();
}
