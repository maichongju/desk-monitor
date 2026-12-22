#include "chart.h"

#include "overlay.h"

#include <string.h>

typedef struct {
    float line, glow;         /* the widths */
    float fill;               /* how strong the fill is at its top */
    float pad;                /* room above the highest and under the lowest value */
    float dot;                /* the radius of the dot at the last value; the line ends this much earlier */
    float base, base_opa;     /* the dashed line: width and strength */
    float dash, dash_gap;
    bool  smooth;
    bool  fade_from_line;     /* the fill is strongest at the highest value, not at the top of the picture */
} look_t;

static const look_t LOOKS[] = {
    [CHART_GLOW] = {.line = 4, .glow = 13, .fill = .5f, .smooth = true},
    [CHART_PRICE] = {.line = 3, .fill = .38f, .pad = 8, .dot = 7, .base = 1.5f, .base_opa = .7f, .dash = 6, .dash_gap = 6,
                     .fade_from_line = true},
    [CHART_SPARK] = {.line = 2, .pad = 4, .base = 1, .base_opa = .45f, .dash = 3, .dash_gap = 4},
};

#define GLOW_OPA   .22f
#define CLOSED_OPA .28f
constexpr float CLOSED_RADIUS = 8;

/* What the picture is made from, apart from the line itself. No pointers: two of them can be compared. */
typedef struct {
    float        base, width, open, close;   /* pixels */
    style_ramp_t color;
    bool         dim;
} frame_t;

typedef struct {
    overlay_t     over;       /* first: overlay.h frees the whole */
    const look_t *look;
    int           clip_left, clip_right;
    bool          drawn;
    frame_t       frame;
    float         columns[];  /* the height of the line at each column (NAN: no line), then as many to work in */
} chart_t;

/* The share of the way from one value to the next at the share `u` of the distance: the mockup's curve, which leaves and
 * reaches every value level. */
static float smooth(float u)
{
    float t = u;
    for (int i = 0; i < 4; i++) {   /* where the curve has come `u` far sideways */
        t -= ((t - 1.5f) * t * t + 1.5f * t - u) / ((3 * t - 3) * t + 1.5f);
    }
    return (3 - 2 * t) * t * t;
}

/* The value at `at` steps from the first one, or the mean of those under a column when there are more values than columns. */
static float value_at(const chart_data_t *d, float at, float step, bool curve)
{
    if (step > 1.0f) {
        int from = (int)ceilf(at - step / 2), to = (int)floorf(at + step / 2), n = 0;
        float sum = 0;
        for (int i = LV_MAX(from, 0); i <= to && i < (int)d->count; i++) {
            if (!isnan(d->values[i])) {
                sum += d->values[i];
                n++;
            }
        }
        return n > 0 ? sum / (float)n : NAN;
    }
    at = LV_CLAMP(0.0f, at, (float)(d->count - 1));
    int i = (int)at;
    float u = at - (float)i, a = d->values[i];
    if (u < .001f) {
        return a;
    }
    float b = d->values[i + 1];
    return a + (b - a) * (curve ? smooth(u) : u);
}

static void draw_closed(chart_t *c, lv_color_t color, float from, float to)
{
    overlay_t *o = &c->over;
    float r = LV_MIN(CLOSED_RADIUS, (to - from) / 2);
    for (int x = LV_MAX((int)from, 0); x < o->w && (float)x < to; x++) {
        for (int y = 0; y < o->h; y++) {
            float cover = overlay_cover(overlay_box_distance((float)x + .5f - from, (float)y + .5f, to - from, (float)o->h, r));
            overlay_mix(o->pixels + (y * o->w + x) * 3, color, cover * CLOSED_OPA);
        }
    }
}

static void draw_base(chart_t *c, lv_color_t color)
{
    overlay_t *o = &c->over;
    const look_t *k = c->look;
    for (int y = LV_MAX((int)(c->frame.base - k->base), 0); y < o->h && (float)y < c->frame.base + k->base; y++) {
        float cover = overlay_cover(fabsf((float)y + .5f - c->frame.base) - k->base / 2);
        for (int x = 0; x < o->w; x++) {
            if (fmodf((float)x, k->dash + k->dash_gap) < k->dash) {
                overlay_mix(o->pixels + (y * o->w + x) * 3, color, cover * k->base_opa);
            }
        }
    }
}

/* The square of the distance from a point to the piece of the line between column `i` and the next. */
static float piece_distance2(const float *line, int i, float x, float y)
{
    float dy = line[i + 1] - line[i], px = x - ((float)i + .5f), py = y - line[i];
    float t = LV_CLAMP(0.0f, (px + py * dy) / (1 + dy * dy), 1.0f);
    float ex = px - t, ey = py - t * dy;
    return ex * ex + ey * ey;
}

/* How much of a pixel lies inside the round bottom corners of the block the chart fills. */
static float corner_cover(const chart_t *c, int x, int y)
{
    int w = c->over.w, h = c->over.h;
    int r = x < c->clip_left ? c->clip_left : x >= w - c->clip_right ? c->clip_right : 0;
    if (y < h - r) {
        return 1;
    }
    float dx = x < c->clip_left ? (float)(r - x) - .5f : (float)x + .5f - (float)(w - r);
    return r == 0 ? 1 : overlay_cover(hypotf(dx, (float)y + .5f - (float)(h - r)) - (float)r);
}

/* The fill, the glow and the line of one column. */
static void draw_column(chart_t *c, int x, lv_color_t color, float fade_from)
{
    overlay_t *o = &c->over;
    const look_t *k = c->look;
    const float *line = c->columns;
    if (k->fill > 0 && !isnan(line[x])) {
        for (int y = LV_MAX((int)line[x], 0); y < o->h; y++) {
            float fade = 1 - ((float)y + .5f - fade_from) / ((float)o->h - fade_from);
            float cover = LV_CLAMP(0.0f, (float)y + 1 - line[x], 1.0f);
            overlay_mix(o->pixels + (y * o->w + x) * 3, color, cover * k->fill * LV_CLAMP(0.0f, fade, 1.0f) * corner_cover(c, x, y));
        }
    }
    float reach = LV_MAX(k->line, k->glow) / 2 + 1;
    int first = LV_MAX(x - (int)reach - 1, 0), last = LV_MIN(x + (int)reach, o->w - 2);
    float top = INFINITY, bottom = -INFINITY;
    for (int i = first; i <= last; i++) {
        if (!isnan(line[i]) && !isnan(line[i + 1])) {
            top = LV_MIN(top, LV_MIN(line[i], line[i + 1]));
            bottom = LV_MAX(bottom, LV_MAX(line[i], line[i + 1]));
        }
    }
    if (top > bottom) {
        return;
    }
    int y1 = LV_MIN((int)(bottom + reach), o->h - 1);
    for (int y = LV_MAX((int)(top - reach), 0); y <= y1; y++) {
        float near = INFINITY;
        for (int i = first; i <= last; i++) {
            if (!isnan(line[i]) && !isnan(line[i + 1])) {
                near = LV_MIN(near, piece_distance2(line, i, (float)x + .5f, (float)y + .5f));
            }
        }
        near = sqrtf(near);
        uint8_t *p = o->pixels + (y * o->w + x) * 3;
        float corner = corner_cover(c, x, y);
        if (k->glow > 0) {
            overlay_mix(p, color, overlay_cover(near - k->glow / 2) * GLOW_OPA * corner);
        }
        overlay_mix(p, color, overlay_cover(near - k->line / 2) * corner);
    }
}

static void draw_dot(chart_t *c, lv_color_t color)
{
    overlay_t *o = &c->over;
    int last = -1;
    for (int x = 0; x < o->w; x++) {
        last = isnan(c->columns[x]) ? last : x;
    }
    if (last < 0) {
        return;
    }
    float r = c->look->dot, cx = (float)last + .5f, cy = c->columns[last];
    for (int y = LV_MAX((int)(cy - r - 1), 0); y < o->h && (float)y < cy + r + 1; y++) {
        for (int x = LV_MAX((int)(cx - r - 1), 0); x < o->w && (float)x < cx + r + 1; x++) {
            float d = hypotf((float)x + .5f - cx, (float)y + .5f - cy) - r;
            overlay_mix(o->pixels + (y * o->w + x) * 3, color, overlay_cover(d));
        }
    }
}

static void draw(chart_t *c)
{
    overlay_t *o = &c->over;
    const frame_t *f = &c->frame;
    lv_color_t back = STYLE_BACKGROUND;
    style_ramp_t ramp = f->dim ? style_dim_ramp(f->color, back) : f->color;
    overlay_begin(o);
    if (f->open > 0 || f->close < (float)o->w) {
        lv_color_t black = f->dim ? style_dim(lv_color_black(), back) : lv_color_black();
        draw_closed(c, black, 0, f->open);
        draw_closed(c, black, f->close, (float)o->w);
    }
    if (!isnan(f->base)) {
        draw_base(c, f->dim ? style_dim(STYLE_CHART_BASE, back) : STYLE_CHART_BASE);
    }
    float fade_from = 0;
    if (c->look->fade_from_line) {
        fade_from = (float)o->h - 1;
        for (int x = 0; x < o->w; x++) {
            fade_from = isnan(c->columns[x]) ? fade_from : LV_MIN(fade_from, c->columns[x]);
        }
    }
    for (int x = 0; x < o->w; x++) {
        draw_column(c, x, overlay_ramp(ramp.from, ramp.to, ((float)x + .5f) / f->width), fade_from);
    }
    if (c->look->dot > 0) {
        draw_dot(c, f->dim ? style_dim(STYLE_TEXT, back) : STYLE_TEXT);
    }
    overlay_end(o);
}

static void redraw_cb(lv_event_t *e)
{
    chart_t *c = lv_event_get_user_data(e);
    if (c->drawn) {
        draw(c);
    }
}

lv_obj_t *chart_create(lv_obj_t *parent, int x, int y, int w, int h, chart_look_t look)
{
    chart_t *c = lv_malloc_zeroed(sizeof *c + (size_t)w * 2 * sizeof c->columns[0]);
    if (c == nullptr) {
        return nullptr;
    }
    if (!overlay_init(&c->over, parent, x, y, w, h, redraw_cb)) {
        lv_free(c);
        return nullptr;
    }
    c->look = &LOOKS[look];
    return c->over.obj;
}

void chart_clip(lv_obj_t *chart, int left, int right)
{
    chart_t *c = lv_obj_get_user_data(chart);
    c->clip_left = left;
    c->clip_right = right;
}

static bool same_number(float a, float b)
{
    return a == b || (isnan(a) && isnan(b));
}

void chart_set(lv_obj_t *chart, const chart_data_t *d)
{
    chart_t *c = lv_obj_get_user_data(chart);
    const look_t *k = c->look;
    int w = c->over.w, h = c->over.h;
    float low = d->low, high = d->high;
    bool based = k->base > 0 && !isnan(d->base);
    if (low == 0 && high == 0) {
        low = based ? d->base : INFINITY;
        high = based ? d->base : -INFINITY;
        for (size_t i = 0; i < d->count; i++) {
            if (!isnan(d->values[i])) {
                low = LV_MIN(low, d->values[i]);
                high = LV_MAX(high, d->values[i]);
            }
        }
    }
    float scale = high > low ? ((float)h - 2 * k->pad) / (high - low) : 0;
    /* All values the same, or none: a line half way up. */
#define HEIGHT_OF(v) (scale > 0 ? (float)h - k->pad - ((v) - low) * scale : (float)h / 2)
    float room = (float)w - (k->dot > 0 ? k->dot + 1 : 0);
    frame_t f = {
        .base = based ? HEIGHT_OF(d->base) : NAN,
        .width = d->filled > 0 ? room * LV_MIN(d->filled, 1.0f) : room,
        .open = d->open * room,
        .close = d->close > 0 ? d->close * room : (float)w,
        .color = d->color,
        .dim = d->dim,
    };
    float *line = c->columns, *next = c->columns + w;
    float step = d->count > 1 ? (float)(d->count - 1) / f.width : 0;
    bool changed = !c->drawn || !same_number(f.base, c->frame.base) || f.width != c->frame.width || f.open != c->frame.open ||
                   f.close != c->frame.close || f.dim != c->frame.dim || !lv_color_eq(f.color.from, c->frame.color.from) ||
                   !lv_color_eq(f.color.to, c->frame.color.to);
    for (int x = 0; x < w; x++) {
        float v = d->count > 1 && (float)x < f.width ? value_at(d, ((float)x + .5f) * step, step, k->smooth) : NAN;
        next[x] = isnan(v) ? NAN : HEIGHT_OF(v);
        changed = changed || !same_number(next[x], line[x]);
    }
#undef HEIGHT_OF
    if (!changed) {
        return;
    }
    memcpy(line, next, (size_t)w * sizeof *line);
    c->frame = f;
    c->drawn = true;
    draw(c);
}
