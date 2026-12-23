/* The list of the Flights page: every plane in range, the closest first. Four rows fit, the rest by scrolling. */
#include "flights_blocks.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "flights/flights_view.h"
#include "text.h"

/* The rows in the block, and what stands in a row, from the block's left edge. */
constexpr int ROWS_X = 11;
constexpr int ROWS_Y = 8;
constexpr int NAME_X = 23;
constexpr int NAME_W = 138;
constexpr int ROUTE_X = 163;
constexpr int ROUTE_GAP = 8;
constexpr int BASELINE = 32;

/* The list is narrower without the title bar, as the radar beside it takes more. */
typedef struct {
    int16_t about_w;                    /* of the words in place of a route */
    int16_t code, altitude, distance, direction;   /* these end here */
} columns_t;

static const columns_t COLUMNS_OF[2] = {[true] = {330, 561, 691, 791, 837}, [false] = {286, 517, 647, 747, 793}};

typedef struct {
    lv_obj_t *row, *name, *from, *chevron, *to, *about, *code, *altitude, *distance, *direction;
    bool      shown, chosen;
} row_t;

static struct {
    lv_obj_t *list;
    row_t     row[FLIGHTS_MAX];
    int       count;
    bool      old, bar;
    void    (*on_tap)(int index);
} fl;

static void tapped(lv_event_t *e)
{
    fl.on_tap((int)(intptr_t)lv_event_get_user_data(e));
}

static lv_obj_t *area(lv_obj_t *parent, int x, int y, int w, int h)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, w, h);
    return obj;
}

static lv_obj_t *words(const row_t *r, int x, lv_text_align_t align, lv_color_t color)
{
    return text_at(r->row, x - ROWS_X, BASELINE, align, STYLE_BODY, flights_ink(color, fl.old));
}

static void build_row(row_t *r, int i, int w)
{
    r->row = area(fl.list, 0, i * GRID_FLIGHTS_ROW_H, w, GRID_FLIGHTS_ROW_H);
    lv_obj_set_scrollable(r->row, false);
    lv_obj_set_style_radius(r->row, GRID_ROW_RADIUS, 0);
    lv_obj_set_style_bg_color(r->row, flights_ink(STYLE_ROW_CHOSEN, fl.old), 0);
    lv_obj_add_event_cb(r->row, tapped, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    r->name = words(r, NAME_X, LV_TEXT_ALIGN_LEFT, STYLE_TEXT);
    text_limit(r->name, NAME_W);
    r->from = words(r, ROUTE_X, LV_TEXT_ALIGN_LEFT, STYLE_QUIET);
    r->chevron = icon_create(r->row, ICON_CHEV, STYLE_ICON_24, flights_ink(STYLE_QUIET, fl.old));
    lv_obj_set_y(r->chevron, (GRID_FLIGHTS_ROW_H - STYLE_ICON_24) / 2);
    r->to = words(r, ROUTE_X, LV_TEXT_ALIGN_LEFT, STYLE_QUIET);
    r->about = words(r, ROUTE_X, LV_TEXT_ALIGN_LEFT, STYLE_QUIET);
    const columns_t *x = &COLUMNS_OF[fl.bar];
    text_limit(r->about, x->about_w);
    r->code = words(r, x->code, LV_TEXT_ALIGN_RIGHT, STYLE_FAILED);
    r->altitude = words(r, x->altitude, LV_TEXT_ALIGN_RIGHT, STYLE_TEXT);
    r->distance = words(r, x->distance, LV_TEXT_ALIGN_RIGHT, STYLE_QUIET);
    r->direction = words(r, x->direction, LV_TEXT_ALIGN_RIGHT, STYLE_QUIET);
    lv_obj_set_hidden(r->row, true);
}

void flights_list_build(lv_obj_t *page, bool old, bool bar, void (*on_tap)(int index))
{
    const layout_rect_t at = layout_grid(bar)->flights_list;
    memset(&fl, 0, sizeof fl);
    fl.old = old;
    fl.bar = bar;
    fl.on_tap = on_tap;
    int w = at.w - 2 * ROWS_X;
    fl.list = area(page, at.x + ROWS_X, at.y + ROWS_Y, w, at.h - 2 * ROWS_Y);
    lv_obj_set_clickable(fl.list, false);   /* under the last row a swipe still changes the page */
    lv_obj_set_scroll_dir(fl.list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(fl.list, LV_SCROLLBAR_MODE_OFF);
    for (int i = 0; i < FLIGHTS_MAX; i++) {
        build_row(&fl.row[i], i, w);
    }
}

static void refresh_route(row_t *r, const flight_t *f)
{
    bool route = flight_has_route(f);
    text_set(r->from, route ? f->from : "");
    text_set(r->to, route ? f->to : "");
    text_set(r->about, route ? "" : flights_about(f));
    if (lv_obj_is_hidden(r->chevron) == route) {
        lv_obj_set_hidden(r->chevron, !route);
    }
    int x = ROUTE_X - ROWS_X + text_width(STYLE_BODY, f->from) + ROUTE_GAP;
    if (route && lv_obj_get_x_aligned(r->chevron) != x) {
        lv_obj_set_x(r->chevron, x);
        lv_obj_set_x(r->to, x + STYLE_ICON_24 + ROUTE_GAP);
    }
}

static void refresh_row(row_t *r, const flight_t *f, int units)
{
    char text[24] = "";
    text_set(r->name, flights_name(f));
    refresh_route(r, f);
    if (flight_emergency(f)) {
        snprintf(text, sizeof text, "%u", (unsigned)f->squawk);
    }
    text_set(r->code, text);
    flights_altitude_text(text, sizeof text, f, units);
    text_set(r->altitude, text);
    flights_distance_text(text, sizeof text, f, units);
    text_set(r->distance, text);
    text_set(r->direction, flights_compass(f->bearing));
}

void flights_list_refresh(const flights_rec_t *rec, int chosen, int units)
{
    for (int i = 0; i < FLIGHTS_MAX; i++) {
        row_t *r = &fl.row[i];
        bool shown = i < rec->count;
        if (shown) {
            refresh_row(r, &rec->f[i], units);
        }
        if (shown != r->shown) {
            r->shown = shown;
            lv_obj_set_hidden(r->row, !shown);
        }
        if (r->chosen != (i == chosen)) {
            r->chosen = i == chosen;
            lv_obj_set_style_bg_opa(r->row, r->chosen ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        }
    }
    if (rec->count < fl.count) {   /* not scrolled past a shorter list */
        lv_obj_update_layout(fl.list);
        lv_obj_readjust_scroll(fl.list, LV_ANIM_OFF);
    }
    fl.count = rec->count;
}

void flights_list_show(int index)
{
    lv_obj_update_layout(fl.list);
    lv_obj_scroll_to_view(fl.row[index].row, LV_ANIM_OFF);
}
