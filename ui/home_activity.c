/* Home: what is going on. The print, the closest plane and the Focus timer: a picture at the left and three lines. */
#include "home_blocks.h"

#include <math.h>
#include <stdio.h>

#include "home_text.h"
#include "clockfmt.h"
#include "ring.h"
#include "text.h"

/* Half a row, and the whole of it. */
typedef struct {
    int          picture;                        /* its size */
    int          words_x, name_y, main_y, line_y;
    style_text_t main;
} shape_t;

#define SHAPE_HALF ((shape_t){120, 163, 51, 100, 134, STYLE_LARGE})
#define SHAPE_WIDE ((shape_t){130, 187, 34, 111, 151, STYLE_VALUE})
constexpr int PICTURE_X = 23;
constexpr int END_PAD = 22;

static bool is_wide(layout_rect_t at)
{
    return at.w >= GRID_HOME_BOTTOM_ROW.w;
}

/* The three lines: a quiet name, the main value, a quiet line. */
static void build_lines(home_canvas_t *c, layout_rect_t at, const shape_t *s, home_ink_t ink, lv_color_t main, int right,
                        lv_obj_t *out[3])
{
    int x = at.x + s->words_x, room = at.x + at.w - right - x;
    out[0] = home_words(c, x, at.y + s->name_y, LV_TEXT_ALIGN_LEFT, STYLE_BODY, ink.quiet);
    out[1] = home_words(c, x, at.y + s->main_y, LV_TEXT_ALIGN_LEFT, s->main, main);
    out[2] = home_words(c, x, at.y + s->line_y, LV_TEXT_ALIGN_LEFT, STYLE_BODY, ink.quiet);
    text_limit(out[0], room);
    text_limit(out[2], room);
}

/* ---- the print ---- */

static struct {
    lv_obj_t  *ring, *percent, *line[3];
    home_lit_t lit;
    bool       old, wide;
} pr;

void home_print_build(home_canvas_t *c, layout_rect_t at, home_data_t data, home_lit_t lit)
{
    bool good = lit == HOME_LIT_NONE || lit == HOME_LIT_PRINT_NEAR;
    lv_color_t quiet = lit == HOME_LIT_NONE ? STYLE_QUIET : lit == HOME_LIT_PRINT_NEAR ? STYLE_TEXT : STYLE_QUIET_LIT;
    home_ink_t ink = home_ink(data, quiet);
    pr.lit = lit;
    pr.old = data == HOME_DATA_OLD;
    pr.wide = is_wide(at);
    shape_t s = pr.wide ? SHAPE_WIDE : SHAPE_HALF;
    lv_color_t main = lit == HOME_LIT_PRINT_FAILED ? STYLE_FAILED : lit == HOME_LIT_PRINT_PAUSED ? STYLE_WARNING : STYLE_TEXT;
    home_block(c, at, lit == HOME_LIT_NONE ? BLOCK_NORMAL : good ? BLOCK_LIT : BLOCK_WARNING, GRID_BLOCK_RADIUS, pr.old);
    pr.ring = ring_create(c->page, at.x + PICTURE_X, at.y + (at.h - s.picture) / 2, s.picture);
    pr.percent = text_create(pr.ring, STYLE_TITLE, ink.text, "");
    lv_obj_center(pr.percent);
    build_lines(c, at, &s, ink, pr.old ? style_dim(main, STYLE_BACKGROUND) : main, END_PAD, pr.line);
}

void home_print_refresh(const printer_rec_t *p, int now_minute, bool use24)
{
    char left[16], words[48];
    snprintf(words, sizeof words, p->percent < 0 ? "--" : "%d%%", p->percent);
    text_set(pr.percent, words);
    style_ramp_t color = pr.lit == HOME_LIT_PRINT_FAILED || pr.lit == HOME_LIT_PRINT_PAUSED ? STYLE_HOT : STYLE_PRINT;
    ring_set(pr.ring, p->percent < 0 ? 0 : (float)p->percent / 100, color, pr.old);
    text_set(pr.line[0], p->file[0] != '\0' ? p->file : "Print");
    switch (pr.lit) {
    case HOME_LIT_PRINT_FAILED:
        text_set(pr.line[1], "Print failed");
        text_set(pr.line[2], "Check the printer. Tap here to dismiss");
        return;
    case HOME_LIT_PRINT_PAUSED:
        text_set(pr.line[1], "Print paused");
        text_set(pr.line[2], "Tap to see why");
        return;
    default:
        break;
    }
    if (p->remaining_min < 0) {
        text_set(pr.line[1], p->state == PRINTER_PREPARE ? "Preparing" : "--");
    } else if (pr.wide && p->remaining_min < 60) {
        snprintf(words, sizeof words, "%d min left", (int)p->remaining_min);
        text_set(pr.line[1], p->remaining_min == 0 ? "Almost done" : words);
    } else {
        printer_fmt_remaining(left, sizeof left, p->remaining_min);
        snprintf(words, sizeof words, pr.wide ? "%s left" : "%s", left);
        text_set(pr.line[1], words);
    }
    home_done_line(words, sizeof words, now_minute, (int)p->remaining_min, use24, !pr.wide);
    text_set(pr.line[2], words);
}

/* ---- the closest plane ---- */

constexpr int PLANE_EDGE = 16;     /* from the middle of the plane to the edge of the radar */
constexpr int ROUTE_GAP = 16;
constexpr int ROUTE_GAP_MIN = 3;
constexpr int COLUMN_W = 158;      /* distance and speed, in the wide block */

static struct {
    lv_obj_t *radar, *plane, *line[3], *from, *icon, *to;
    lv_obj_t *distance, *speed;    /* in the wide block only */
    int       size, x, room;       /* of the radar; of the words */
    int       heading, dx, dy;     /* what the plane on the radar shows */
    bool      wide;
} pl;

static lv_obj_t *disc(lv_obj_t *parent, int size, lv_color_t edge, int width, lv_color_t fill, lv_opa_t opa)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_set_clickable(obj, false);
    lv_obj_set_scrollable(obj, false);
    lv_obj_set_size(obj, size, size);
    lv_obj_set_style_radius(obj, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_color(obj, edge, 0);
    lv_obj_set_style_border_width(obj, width, 0);
    lv_obj_set_style_bg_color(obj, fill, 0);
    lv_obj_set_style_bg_opa(obj, opa, 0);
    return obj;
}

static void build_radar(home_canvas_t *c, int x, int y, bool dim)
{
    lv_color_t edge = STYLE_RADAR_EDGE, ring = STYLE_RADAR_RING, white = STYLE_TEXT, north = STYLE_QUIET;
    if (dim) {
        edge = style_dim(edge, STYLE_BACKGROUND);
        ring = style_dim(ring, STYLE_BACKGROUND);
        white = style_dim(white, STYLE_BACKGROUND);
        north = style_dim(north, STYLE_BACKGROUND);
    }
    pl.radar = disc(c->page, pl.size, edge, 2, STYLE_RADAR, LV_OPA_COVER);
    lv_obj_set_pos(pl.radar, x, y);
    lv_obj_center(disc(pl.radar, pl.size / 2, ring, 2, STYLE_RADAR, LV_OPA_TRANSP));
    lv_obj_center(disc(pl.radar, 8, white, 0, white, LV_OPA_COVER));
    lv_obj_t *tick = disc(pl.radar, 0, north, 0, north, LV_OPA_COVER);
    lv_obj_set_style_radius(tick, 0, 0);
    lv_obj_set_size(tick, 3, 9);
    lv_obj_align(tick, LV_ALIGN_TOP_MID, 0, 1);
    pl.plane = icon_create(pl.radar, ICON_PLANE, STYLE_ICON_24, white);
    pl.heading = -2;
}

static lv_obj_t *build_column(home_canvas_t *c, int x, int baseline, const char *name, home_ink_t ink)
{
    text_set(home_words(c, x, baseline, LV_TEXT_ALIGN_LEFT, STYLE_LABEL, ink.quiet), name);
    return home_words(c, x, baseline + 36, LV_TEXT_ALIGN_LEFT, STYLE_TITLE, ink.text);
}

void home_plane_build(home_canvas_t *c, layout_rect_t at, home_data_t data)
{
    home_ink_t ink = home_ink(data, STYLE_QUIET);
    bool dim = data == HOME_DATA_OLD;
    pl.wide = is_wide(at);
    pl.radar = nullptr;
    shape_t s = pl.wide ? (shape_t){130, 183, 43, 103, 142, STYLE_SHORT} : (shape_t){120, 161, 55, 94, 129, STYLE_TITLE};
    pl.size = s.picture;
    pl.x = at.x + s.words_x;
    int right = END_PAD + (pl.wide ? COLUMN_W + 30 : 0);
    pl.room = at.x + at.w - right - pl.x;
    home_block(c, at, BLOCK_NORMAL, GRID_BLOCK_RADIUS, dim);
    if (data == HOME_DATA_LOADING) {
        int x = at.x + (pl.wide ? 171 : 161);
        home_shape(c, at.x + PICTURE_X, at.y + (at.h - 124) / 2, 124, 124, false);
        home_shape(c, x, at.y + 26, pl.wide ? 180 : 120, 22, false);
        home_shape(c, x, at.y + 62, pl.wide ? 300 : 180, 46, false);
        home_shape(c, x, at.y + 122, pl.wide ? 230 : 150, 22, false);
        return;
    }
    build_radar(c, at.x + PICTURE_X, at.y + (at.h - s.picture) / 2, dim);
    build_lines(c, at, &s, ink, ink.text, right, pl.line);
    text_set_color(pl.line[2], ink.text);
    pl.from = pl.line[1];   /* the callsign, when there is no route */
    pl.to = home_words(c, pl.x, at.y + s.main_y, LV_TEXT_ALIGN_LEFT, s.main, ink.text);
    pl.icon = icon_create(c->page, ICON_PLANE, STYLE_ICON_24, ink.text);
    lv_image_set_rotation(pl.icon, 900);
    lv_obj_set_pos(pl.icon, pl.x, at.y + s.main_y - (pl.wide ? 32 : 23));
    if (pl.wide) {
        int x = at.x + at.w - END_PAD - COLUMN_W;
        pl.distance = build_column(c, x, at.y + 34, "Distance", ink);
        pl.speed = build_column(c, x, at.y + 111, "Speed", ink);
    }
}

/* From where to where, with a plane between; or, without a route, what the plane is called. */
static void refresh_route(const flight_t *f)
{
    bool route = flight_has_route(f);
    text_set(pl.from, route ? f->from : f->callsign[0] != '\0' ? f->callsign : f->reg[0] != '\0' ? f->reg : "No callsign");
    text_set(pl.to, route ? f->to : "");
    lv_obj_set_hidden(pl.icon, !route);
    if (route) {
        lv_obj_update_layout(pl.from);
        lv_obj_update_layout(pl.to);
        int from = (int)lv_obj_get_width(pl.from);
        int spare = (pl.room - from - STYLE_ICON_24 - (int)lv_obj_get_width(pl.to)) / 2;
        int gap = LV_CLAMP(ROUTE_GAP_MIN, spare, ROUTE_GAP);   /* wide letters move closer together */
        int x = pl.x + from + gap;
        if (lv_obj_get_x_aligned(pl.icon) != x) {
            lv_obj_set_x(pl.icon, x);
            lv_obj_set_x(pl.to, x + STYLE_ICON_24 + gap);
        }
    }
}

/* The plane where it is, turned to its heading; one that sends no heading is not turned. */
static void refresh_radar(const flight_t *f, int radius_nm)
{
    float share = radius_nm > 0 ? (float)f->dist_dnm / 10 / (float)radius_nm : 1;
    float way = LV_MIN(share, 1.0f) * (float)(pl.size / 2 - PLANE_EDGE), turn = (float)f->bearing * 0.0174533f;
    way = LV_MAX(way, 20.0f);   /* clear of the dot in the middle */
    int dx = (int)lroundf(way * sinf(turn)), dy = (int)lroundf(-way * cosf(turn));
    if (dx != pl.dx || dy != pl.dy || f->heading != pl.heading) {
        pl.dx = dx;
        pl.dy = dy;
        pl.heading = f->heading;
        lv_obj_align(pl.plane, LV_ALIGN_CENTER, dx, dy);
        lv_image_set_rotation(pl.plane, f->heading < 0 ? 0 : f->heading * 10);
    }
}

void home_plane_refresh(const flights_rec_t *flights, int units)
{
    if (pl.radar == nullptr) {
        return;   /* loading */
    }
    const flight_t *f = &flights->f[0];   /* nearest first */
    char number[16], distance[32], words[48];
    text_set(pl.line[0], f->airline[0] != '\0' ? f->airline : f->type[0] != '\0' ? f->type : "Closest plane");
    refresh_route(f);
    refresh_radar(f, flights->radius_nm != 0 ? flights->radius_nm : FLIGHT_RADIUS_NM);
    flights_fmt_dist_u(number, sizeof number, f->dist_dnm, units);
    snprintf(distance, sizeof distance, "%s %s %s", number, flights_unit_dist(units), flights_compass(f->bearing));
    if (!pl.wide) {
        text_set(pl.line[2], distance);
        return;
    }
    text_set(pl.distance, distance);
    flights_fmt_speed_u(number, sizeof number, f->speed_kt, units);
    snprintf(words, sizeof words, "%s %s", number, flights_unit_speed(units));
    text_set(pl.speed, words);
    flights_fmt_alt_u(number, sizeof number, f->alt_ft, units);
    snprintf(words, sizeof words, "%s %s%s", number, flights_unit_alt(units),
             f->vrate_fpm > 0 ? ", climbing" : f->vrate_fpm < 0 ? ", descending" : "");
    text_set(pl.line[2], words);
}

/* ---- the Focus timer ---- */

static struct {
    lv_obj_t *ring, *line[3];
    bool      up, wide;
} fc;

void home_focus_build(home_canvas_t *c, layout_rect_t at, bool up)
{
    home_ink_t ink = home_ink(HOME_DATA_READY, up ? STYLE_TEXT : STYLE_QUIET);
    fc.up = up;
    fc.wide = is_wide(at);
    shape_t s = fc.wide ? SHAPE_WIDE : SHAPE_HALF;
    home_block(c, at, up ? BLOCK_FOCUS_UP : BLOCK_NORMAL, GRID_BLOCK_RADIUS, false);
    fc.ring = ring_create(c->page, at.x + PICTURE_X, at.y + (at.h - s.picture) / 2, s.picture);
    lv_obj_center(icon_create(fc.ring, up ? ICON_CHECK : ICON_CLOCK, up ? STYLE_ICON_72 : STYLE_ICON_36, STYLE_TEXT));
    build_lines(c, at, &s, ink, STYLE_TEXT, END_PAD, fc.line);
}

void home_focus_refresh(const focus_t *f, bool use24)
{
    char words[40], time[16], half[4];
    if (fc.up) {
        snprintf(words, sizeof words, "Focus, %d min", (int)f->minutes);
        text_set(fc.line[0], words);
        text_set(fc.line[1], "Time is up");
        text_set(fc.line[2], "Take a break");
        ring_set(fc.ring, 1, STYLE_FOCUS_UP, false);
        return;
    }
    text_set(fc.line[0], "Focus");
    snprintf(words, sizeof words, fc.wide ? "%d min left" : "%d min", focus_minutes_left(f));
    text_set(fc.line[1], words);
    words[0] = '\0';
    if (f->state == FOCUS_PAUSED) {
        snprintf(words, sizeof words, "Paused");
    } else if (f->end_minute >= 0) {
        clockfmt_time(time, sizeof time, half, sizeof half, f->end_minute / 60, f->end_minute % 60, use24);
        snprintf(words, sizeof words, half[0] != '\0' && !fc.wide ? "Ends %s%s%s" : "Ends at %s%s%s", time, half[0] != '\0' ? " " : "", half);
    }
    text_set(fc.line[2], words);
    ring_set(fc.ring, (float)focus_seconds(f) / (float)(f->minutes * 60), STYLE_FOCUS, false);
}
