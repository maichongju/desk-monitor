/* The radar of the Flights page. Its dial is one still picture; the planes are small icons on it, so a plane that moves
 * redraws only the place it leaves and the place it goes to. */
#include "flights_blocks.h"

#include <string.h>

#include "flights/flights_view.h"
#include "overlay.h"
#include "text.h"

/* The dial. */
constexpr float LINE = 1.5f;
constexpr float TICK = 5;              /* every 5 degrees, */
constexpr float TICK_LONG = 11;        /* every 30, none where a letter stands */
constexpr float HOME = 6;
constexpr float GAP_X = 3;             /* the lines stop around the numbers of the rings */
constexpr float GAP_Y = 10;
constexpr int   DIAGONAL_1000 = 707;   /* the numbers stand to the north east */

/* Baselines of the letters and the numbers, from the middle. */
constexpr int SIDE_Y = 7;
typedef struct {
    int16_t north, south, side;
} letters_t;
static const letters_t LETTERS[2] = {[true] = {-148, 162, 154}, [false] = {-168, 182, 174}};
constexpr int CREDIT = 14;             /* whose planes these are, in the corner beside the ring; its terms ask for it */

constexpr int MARK = 48;               /* the circle around the chosen plane */
constexpr int MARK_EDGE = 2;
constexpr int DOT = 14;                /* a plane that does not say where it flies */

typedef struct {
    int16_t x, y, heading;
    bool    shown, chosen, emergency;
} spot_t;

typedef struct {
    overlay_t over;                    /* first: overlay.h frees the whole */
    int       gap_w[2];                /* of the numbers at the inner and the outer ring */
    int       ring;                    /* the radius of the outer one */
    bool      old, drawn;
} dial_t;

static struct {
    dial_t   *dial;
    bool      old, bar;
    struct {
        lv_obj_t *icon, *dot;
        spot_t    spot;
    } plane[FLIGHTS_MAX];
    lv_obj_t *mark, *mark_icon, *mark_dot;
    spot_t    marked;
} fr;

/* ---- the dial ---- */

static int ring_of(int ring, int i)
{
    return i == 0 ? ring / 2 : ring;
}

/* How much of a pixel the short lines at the edge cover. */
static float tick_cover(int ring, float x, float y, float distance)
{
    if (distance < (float)ring - TICK_LONG - 1 || distance > (float)ring) {
        return 0;
    }
    constexpr float STEP = 0.08726646f;   /* 5 degrees */
    int   index = (int)lroundf(atan2f(x, -y) / STEP);
    float turn = (float)index * STEP;
    if (index % 18 == 0) {
        return 0;
    }
    float along = x * sinf(turn) - y * cosf(turn), across = fabsf(x * cosf(turn) + y * sinf(turn));
    float inner = (float)ring - (index % 6 == 0 ? TICK_LONG : TICK);
    return overlay_cover(across - LINE / 2) * overlay_cover(inner - along);
}

static bool in_gap(const dial_t *d, float x, float y)
{
    for (int i = 0; i < 2; i++) {
        float at = (float)(ring_of(d->ring, i) * DIAGONAL_1000 / 1000);
        if (fabsf(x - at) < (float)d->gap_w[i] / 2 + GAP_X && fabsf(y + at) < GAP_Y) {
            return true;
        }
    }
    return false;
}

static void draw(dial_t *d)
{
    overlay_t *o = &d->over;
    lv_color_t outer = flights_ink(STYLE_DIAL, d->old), inner = flights_ink(STYLE_DIAL_INNER, d->old);
    lv_color_t line = flights_ink(STYLE_DIAL_LINE, d->old), home = flights_ink(STYLE_TEXT, d->old);
    float middle = (float)o->w / 2, ring = (float)d->ring;
    overlay_begin(o);
    for (int row = 0; row < o->h; row++) {
        for (int col = 0; col < o->w; col++) {
            float x = (float)col + .5f - middle, y = (float)row + .5f - middle, distance = hypotf(x, y);
            if (distance > ring + 2) {
                continue;
            }
            uint8_t *p = o->pixels + (row * o->w + col) * 3;
            overlay_mix(p, outer, overlay_cover(distance - ring));
            overlay_mix(p, inner, overlay_cover(distance - (float)(d->ring / 2)));
            if (!in_gap(d, x, y)) {
                float off = LV_MIN(fabsf(distance - ring), fabsf(distance - (float)(d->ring / 2)));
                overlay_mix(p, line, overlay_cover(off - LINE / 2));
                overlay_mix(p, line, tick_cover(d->ring, x, y, distance));
            }
            overlay_mix(p, home, overlay_cover(distance - HOME));
        }
    }
    d->drawn = true;
    overlay_end(o);
}

static void redraw_cb(lv_event_t *e)
{
    draw(lv_event_get_user_data(e));
}

void flights_radar_draw(void)
{
    if (fr.dial != nullptr && !fr.dial->drawn) {
        draw(fr.dial);
    }
}

/* ---- building ---- */

static void letter(lv_obj_t *radar, int x, int y, lv_color_t color, const char *text)
{
    text_place(text_create(radar, STYLE_LABEL, flights_ink(color, fr.old), text), flights_middle_x(fr.bar) + x, flights_middle_y(fr.bar) + y,
               LV_TEXT_ALIGN_CENTER);
}

static lv_obj_t *box(lv_obj_t *parent, int w, int h)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_set_clickable(obj, false);
    lv_obj_set_scrollable(obj, false);
    lv_obj_set_size(obj, w, h);
    return obj;
}

static lv_obj_t *disc(lv_obj_t *parent, int size, lv_color_t color)
{
    lv_obj_t *obj = box(parent, size, size);
    lv_obj_set_style_radius(obj, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(obj, color, 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    return obj;
}

static void build_mark(lv_obj_t *radar)
{
    fr.mark = disc(radar, MARK, flights_ink(STYLE_BUTTON, fr.old));
    lv_obj_set_style_border_width(fr.mark, MARK_EDGE, 0);
    lv_obj_set_style_border_color(fr.mark, flights_ink(STYLE_TEXT, fr.old), 0);
    fr.mark_icon = icon_create(fr.mark, ICON_PLANE, STYLE_ICON_36, STYLE_TEXT);
    lv_obj_center(fr.mark_icon);
    fr.mark_dot = disc(fr.mark, DOT, STYLE_TEXT);
    lv_obj_center(fr.mark_dot);
    lv_obj_set_hidden(fr.mark, true);
}

void flights_radar_build(lv_obj_t *page, int radius_nm, int units, bool old, bool bar)
{
    const layout_rect_t at = layout_grid(bar)->flights_radar;
    const letters_t *l = &LETTERS[bar];
    const int ring = flights_ring(bar), dial = 2 * ring + 4;
    memset(&fr, 0, sizeof fr);
    fr.old = old;
    fr.bar = bar;
    char number[2][8];
    flights_fmt_ring(number[0], sizeof number[0], radius_nm, units);
    flights_fmt_outer(number[1], sizeof number[1], radius_nm, units);

    fr.dial = lv_malloc_zeroed(sizeof *fr.dial);
    bool ok = fr.dial != nullptr && overlay_init(&fr.dial->over, page, at.x + flights_middle_x(bar) - dial / 2,
                                                 at.y + flights_middle_y(bar) - dial / 2, dial, dial, redraw_cb);
    LV_ASSERT_MSG(ok, "no memory for the radar");
    if (!ok) {
        lv_free(fr.dial);
        fr.dial = nullptr;
        return;
    }
    fr.dial->old = old;
    fr.dial->ring = ring;
    lv_obj_t *radar = box(page, at.w, at.h);   /* what stands on the dial; nothing reaches out of the block */
    lv_obj_set_pos(radar, at.x, at.y);
    letter(radar, 0, l->north, STYLE_TEXT, "N");
    letter(radar, l->side, SIDE_Y, STYLE_QUIET, "E");
    letter(radar, 0, l->south, STYLE_QUIET, "S");
    letter(radar, -l->side, SIDE_Y, STYLE_QUIET, "W");
    text_set(text_at(radar, CREDIT, at.h - CREDIT, LV_TEXT_ALIGN_LEFT, STYLE_LABEL, flights_ink(STYLE_QUIET, old)), "adsb.fi");
    for (int i = 0; i < 2; i++) {
        int to = ring_of(ring, i) * DIAGONAL_1000 / 1000;
        fr.dial->gap_w[i] = text_width(STYLE_LABEL, number[i]);
        letter(radar, to, SIDE_Y - to, STYLE_QUIET, number[i]);
    }
    for (int i = 0; i < FLIGHTS_MAX; i++) {
        fr.plane[i].icon = icon_create(radar, ICON_PLANE, STYLE_ICON_24, STYLE_PLANE);
        fr.plane[i].dot = disc(radar, DOT, STYLE_PLANE);
        lv_obj_set_hidden(fr.plane[i].icon, true);
        lv_obj_set_hidden(fr.plane[i].dot, true);
    }
    build_mark(radar);
}

/* ---- the planes ---- */

static bool same_spot(const spot_t *a, const spot_t *b)
{
    return a->x == b->x && a->y == b->y && a->heading == b->heading && a->shown == b->shown && a->chosen == b->chosen &&
           a->emergency == b->emergency;
}

static void set_icon(lv_obj_t *icon, lv_obj_t *dot, const spot_t *s, lv_color_t color)
{
    bool turned = s->heading >= 0;
    lv_obj_set_hidden(icon, !turned);
    lv_obj_set_hidden(dot, turned);
    icon_set_color(icon, color);
    lv_obj_set_style_bg_color(dot, color, 0);
    if (turned) {
        lv_image_set_rotation(icon, s->heading * 10);
    }
}

static void set_plane(int i, const spot_t *s)
{
    if (same_spot(s, &fr.plane[i].spot)) {
        return;
    }
    fr.plane[i].spot = *s;
    lv_obj_t *icon = fr.plane[i].icon, *dot = fr.plane[i].dot;
    if (!s->shown || s->chosen) {   /* the chosen one is drawn by the mark */
        lv_obj_set_hidden(icon, true);
        lv_obj_set_hidden(dot, true);
        return;
    }
    set_icon(icon, dot, s, flights_ink(s->emergency ? STYLE_FAILED : STYLE_PLANE, fr.old));
    int mx = flights_middle_x(fr.bar), my = flights_middle_y(fr.bar);
    lv_obj_set_pos(icon, mx + s->x - STYLE_ICON_24 / 2, my + s->y - STYLE_ICON_24 / 2);
    lv_obj_set_pos(dot, mx + s->x - DOT / 2, my + s->y - DOT / 2);
}

static void set_mark(const spot_t *s)
{
    if (same_spot(s, &fr.marked)) {
        return;
    }
    fr.marked = *s;
    lv_obj_set_hidden(fr.mark, !s->shown);
    if (!s->shown) {
        return;
    }
    set_icon(fr.mark_icon, fr.mark_dot, s, flights_ink(s->emergency ? STYLE_FAILED : STYLE_TEXT, fr.old));
    /* At the very edge the circle moves in by a few pixels, so that it stays whole. */
    const layout_rect_t at = layout_grid(fr.bar)->flights_radar;
    int x = LV_CLAMP(1, flights_middle_x(fr.bar) + s->x - MARK / 2, at.w - MARK - 1);
    int y = LV_CLAMP(1, flights_middle_y(fr.bar) + s->y - MARK / 2, at.h - MARK - 1);
    lv_obj_set_pos(fr.mark, x, y);
}

void flights_radar_refresh(const flights_rec_t *rec, int chosen)
{
    if (fr.dial == nullptr) {
        return;
    }
    spot_t mark = {};
    for (int i = 0; i < FLIGHTS_MAX; i++) {
        spot_t s = {};
        if (i < rec->count) {
            const flight_t *f = &rec->f[i];
            int x, y;
            flights_radar_place(f, rec->radius_nm != 0 ? rec->radius_nm : FLIGHT_RADIUS_NM, flights_ring(fr.bar), &x, &y);
            s = (spot_t){.x = (int16_t)x, .y = (int16_t)y, .heading = f->heading, .shown = true, .chosen = i == chosen,
                         .emergency = flight_emergency(f)};
        }
        set_plane(i, &s);
        if (s.chosen) {
            mark = s;
        }
    }
    set_mark(&mark);
}
