#include "weather/weather_draw.h"

#include <math.h>
#include <string.h>

/* The drawings live in a square of 64 units, the same as the mockups. */

#define GOLD       0xF2B84B
#define GOLD_LIGHT 0xF8CF7A
#define MIST       0xE9ECF5
#define CYAN       0x5CD6D0
#define FOG        0x8E96B0
#define MOON       0xDCE2F5
#define MOON_SPOT  0xC3CBE6

#define TAU 6.2831853f

typedef enum { FALL_DROP, FALL_FLAKE } fall_kind_t;

/* One drop or flake. It starts hidden behind the cloud, so it needs no fade-in, and has its own speed, so the
 * pattern does not visibly repeat. */
typedef struct {
    uint8_t  kind;
    float    x, size;       /* size: half the width of a drop, the radius of a flake */
    float    opa;           /* the far ones are fainter */
    uint16_t period, shift; /* ms */
} fall_t;

typedef struct {
    float x, y, r;
    uint16_t shift;
} star_t;

typedef struct {
    bool          cloud, moon, bolt, fog;
    uint32_t      cloud_light, cloud_dark;
    float         cloud_x, cloud_y, cloud_k;
    float         sun_x, sun_y, sun_r, sun_ray; /* no sun when sun_r is 0 */
    float         moon_x, moon_y, moon_k;
    star_t        stars[2];
    int           star_count;
    const fall_t *falls;
    int           fall_count;
    float         fall_rest;                    /* what falls ends here in the mockup's resting picture, which sets the size */
    uint8_t       interval;
} scene_t;

/* Parts fall from FALL_TOP (behind the cloud, whose base is at 44) to FALL_END. */
#define FALL_TOP 40.0f
#define FALL_END 55.5f
#define FALL_STILL .69f   /* where a still picture shows it, a share of the way */

static const fall_t RAIN[] = {
    {FALL_DROP, 28.0f, 1.10f, .55f, 1500, 300},  {FALL_DROP, 38.0f, 1.10f, .55f, 1430, 1000},
    {FALL_DROP, 46.0f, 1.10f, .55f, 1570, 640},  {FALL_DROP, 25.0f, 1.55f, 1.0f, 1210, 0},
    {FALL_DROP, 34.0f, 1.55f, 1.0f, 1130, 700},  {FALL_DROP, 43.5f, 1.55f, 1.0f, 1270, 330},
};
static const fall_t DRIZZLE[] = {
    {FALL_DROP, 24.0f, .95f, .9f, 1900, 0},   {FALL_DROP, 31.0f, .95f, .9f, 1780, 900},
    {FALL_DROP, 38.0f, .95f, .9f, 1960, 350}, {FALL_DROP, 44.0f, .95f, .9f, 1840, 1300},
};
static const fall_t SNOW[] = {
    {FALL_FLAKE, 28.0f, 1.6f, .6f, 5600, 1500}, {FALL_FLAKE, 39.0f, 1.6f, .6f, 5900, 4300},
    {FALL_FLAKE, 22.5f, 2.3f, 1.0f, 4300, 0},   {FALL_FLAKE, 33.5f, 2.3f, 1.0f, 4600, 2500},
    {FALL_FLAKE, 44.5f, 2.3f, 1.0f, 4100, 1300},
};
static const fall_t SLEET[] = {
    {FALL_DROP, 27.0f, 1.45f, 1.0f, 1250, 0},   {FALL_DROP, 43.5f, 1.45f, 1.0f, 1310, 600},
    {FALL_FLAKE, 22.0f, 1.9f, .65f, 3900, 2200}, {FALL_FLAKE, 34.0f, 2.3f, 1.0f, 3500, 900},
};

#define LEN(a) (int)(sizeof(a) / sizeof(a)[0])
#define CLOUD_LIGHT .cloud = true, .cloud_light = 0xE1E7F5, .cloud_dark = 0xA4AFCB
#define CLOUD_MID   .cloud = true, .cloud_light = 0xB5BFD8, .cloud_dark = 0x7F8AA8
#define CLOUD_DARK  .cloud = true, .cloud_light = 0x8D98B6, .cloud_dark = 0x657090

/* Intervals: rain moves about a pixel in 33 ms. The rest moves so little that 50 ms (20 a second) shows no steps. */
static const scene_t SCENES[WEATHER_GLYPH_COUNT] = {
    [WEATHER_GLYPH_CLEAR_DAY] = {.sun_x = 32, .sun_y = 32, .sun_r = 11, .sun_ray = 7, .interval = 50},
    [WEATHER_GLYPH_CLEAR_NIGHT] = {.moon = true, .moon_k = 1, .stars = {{50, 16, 1.8f, 0}, {56, 30, 1.4f, 1700}},
                                   .star_count = 2, .interval = 50},
    [WEATHER_GLYPH_PARTLY_DAY] = {.sun_x = 23, .sun_y = 23, .sun_r = 9, .sun_ray = 6, CLOUD_LIGHT, .cloud_x = 8,
                                  .cloud_y = 8, .cloud_k = .85f, .interval = 50},
    [WEATHER_GLYPH_PARTLY_NIGHT] = {.moon = true, .moon_x = -3, .moon_y = -3, .moon_k = .6f,
                                    .stars = {{46, 14, 1.6f, 0}}, .star_count = 1, CLOUD_MID, .cloud_x = 8,
                                    .cloud_y = 8, .cloud_k = .85f, .interval = 50},
    [WEATHER_GLYPH_OVERCAST] = {CLOUD_LIGHT, .cloud_k = 1},
    [WEATHER_GLYPH_FOG] = {CLOUD_MID, .cloud_y = -9, .cloud_k = 1, .fog = true, .interval = 50},
    [WEATHER_GLYPH_DRIZZLE] = {CLOUD_MID, .cloud_y = -6, .cloud_k = 1, .falls = DRIZZLE, .fall_count = LEN(DRIZZLE),
                               .fall_rest = 54.1f,
                               .interval = 33},
    [WEATHER_GLYPH_RAIN] = {CLOUD_MID, .cloud_y = -6, .cloud_k = 1, .falls = RAIN, .fall_count = LEN(RAIN),
                            .fall_rest = 55.5f,
                            .interval = 33},
    [WEATHER_GLYPH_STORM] = {CLOUD_DARK, .cloud_y = -10, .cloud_k = 1, .bolt = true, .interval = 33},
    [WEATHER_GLYPH_SNOW] = {CLOUD_MID, .cloud_y = -6, .cloud_k = 1, .falls = SNOW, .fall_count = LEN(SNOW),
                            .fall_rest = 52.4f,
                            .interval = 50},
    [WEATHER_GLYPH_SLEET] = {CLOUD_MID, .cloud_y = -6, .cloud_k = 1, .falls = SLEET, .fall_count = LEN(SLEET),
                             .fall_rest = 55.5f,
                             .interval = 33},
};

static const float BOLT[6][2] = {{35, 40}, {27, 52}, {33, 52}, {29, 62}, {41, 48}, {34, 48}};
#define BOLT_TOP    40.0f
#define BOLT_BOTTOM 62.0f

/* The still pictures stand side by side, so every cloud in them has the same size: STILL_UNITS units always fill the
 * picture, and what is under the cloud is drawn a little shorter to fit. */
#define STILL_UNITS       52.0f
#define STILL_CLOUD_Y     -6.0f
#define STILL_FOG_1       48.0f
#define STILL_FOG_2       53.5f
#define STILL_BOLT_BOTTOM 56.0f

/* ---------------------------------------------------------------- pixels */

static float clamp01(float v)
{
    return v < 0 ? 0 : v > 1 ? 1 : v;
}

/* `a` is 0..256 */
static inline void blend(uint8_t *p, uint32_t rgb, int a)
{
    int b = (int)(rgb & 0xFF), g = (int)(rgb >> 8 & 0xFF), r = (int)(rgb >> 16);
    if (a >= 256) {
        p[0] = (uint8_t)b, p[1] = (uint8_t)g, p[2] = (uint8_t)r;
        return;
    }
    p[0] = (uint8_t)(p[0] + (((b - p[0]) * a + 128) >> 8));
    p[1] = (uint8_t)(p[1] + (((g - p[1]) * a + 128) >> 8));
    p[2] = (uint8_t)(p[2] + (((r - p[2]) * a + 128) >> 8));
}

static weather_box_t box_union(weather_box_t a, weather_box_t b)
{
    if (a.x1 <= a.x0 || a.y1 <= a.y0) {
        return b;
    }
    if (b.x1 <= b.x0 || b.y1 <= b.y0) {
        return a;
    }
    return (weather_box_t){a.x0 < b.x0 ? a.x0 : b.x0, a.y0 < b.y0 ? a.y0 : b.y0,
                           a.x1 > b.x1 ? a.x1 : b.x1, a.y1 > b.y1 ? a.y1 : b.y1};
}

/* ---------------------------------------------------------------- moving parts */

/* A line with round ends, in pixels; a dot when both ends are the same. */
typedef struct {
    float    ax, ay, bx, by, r;
    uint32_t rgb;
    int      opa; /* 0..256 */
    bool     bolt;
} part_t;

#define PARTS_MAX 12

static weather_box_t part_box(const part_t *p, int px)
{
    float x0 = fminf(p->ax, p->bx) - p->r - .5f, x1 = fmaxf(p->ax, p->bx) + p->r + .5f;
    float y0 = fminf(p->ay, p->by) - p->r - .5f, y1 = fmaxf(p->ay, p->by) + p->r + .5f;
    weather_box_t b = {(int)floorf(x0), (int)floorf(y0), (int)ceilf(x1), (int)ceilf(y1)};
    b.x0 = b.x0 < 0 ? 0 : b.x0;
    b.y0 = b.y0 < 0 ? 0 : b.y0;
    b.x1 = b.x1 > px ? px : b.x1;
    b.y1 = b.y1 > px ? px : b.y1;
    return b;
}

static void draw_line(uint8_t *pixels, size_t stride, int px, const part_t *p)
{
    weather_box_t b = part_box(p, px);
    float dx = p->bx - p->ax, dy = p->by - p->ay, len2 = dx * dx + dy * dy;
    float inv = len2 > 0 ? 1 / len2 : 0;
    float inner = p->r > .5f ? (p->r - .5f) * (p->r - .5f) : 0, outer = (p->r + .5f) * (p->r + .5f);
    for (int y = b.y0; y < b.y1; y++) {
        uint8_t *row = pixels + (size_t)y * stride + (size_t)b.x0 * 3;
        float vy = (float)y + .5f - p->ay, vx = (float)b.x0 + .5f - p->ax;
        bool entered = false;
        for (int x = b.x0; x < b.x1; x++, row += 3, vx += 1) {
            float t = (vx * dx + vy * dy) * inv;
            t = t < 0 ? 0 : t > 1 ? 1 : t;
            float ex = vx - t * dx, ey = vy - t * dy, d2 = ex * ex + ey * ey;
            if (d2 >= outer) {
                if (entered) {
                    break;   /* the shape has no hollows: the rest of the row is outside */
                }
                continue;
            }
            entered = true;
            /* The square root only where the edge crosses the pixel */
            int a = d2 <= inner ? p->opa : (int)((p->r + .5f - sqrtf(d2)) * (float)p->opa);
            blend(row, p->rgb, a);
        }
    }
}

/* ---------------------------------------------------------------- shapes that are drawn once */

static float circle(float x, float y, float cx, float cy, float r)
{
    return r - sqrtf((x - cx) * (x - cx) + (y - cy) * (y - cy));
}

/* How far (x, y) is inside a polygon, negative outside */
static float polygon(float x, float y, const float (*pt)[2], int n)
{
    float d = 1e9f;
    bool in = false;
    for (int i = 0, j = n - 1; i < n; j = i++) {
        float ex = pt[j][0] - pt[i][0], ey = pt[j][1] - pt[i][1], wx = x - pt[i][0], wy = y - pt[i][1];
        float t = clamp01((wx * ex + wy * ey) / (ex * ex + ey * ey));
        float bx = wx - ex * t, by = wy - ey * t;
        d = fminf(d, bx * bx + by * by);
        if ((pt[i][1] > y) != (pt[j][1] > y) && x < ex * (y - pt[i][1]) / ey + pt[i][0]) {
            in = !in;
        }
    }
    return in ? sqrtf(d) : -sqrtf(d);
}

static float cloud_shape(float x, float y)
{
    static const float base[4][2] = {{22, 50}, {21, 34.06f}, {42.83f, 32.09f}, {44, 50}};
    float d = fmaxf(circle(x, y, 22, 42, 8), fmaxf(circle(x, y, 32, 34, 11), circle(x, y, 44, 41, 9)));
    return d > 1 ? d : fmaxf(d, polygon(x, y, base, 4));
}

static float moon_shape(float x, float y)
{
    return fminf(circle(x, y, 37.04f, 31.98f, 22), -circle(x, y, 46, 28, 19.7f));
}

/* Coverage 0..256 for a distance in units, with `k` pixels to a unit */
static int cover(float d, float k)
{
    return (int)(clamp01(d * k + .5f) * 256 + .5f);
}

static void over(uint8_t *p, uint32_t rgb, int a)   /* onto a premultiplied pixel */
{
    for (int c = 0; c < 3; c++) {
        int v = (int)(rgb >> (c * 8) & 0xFF);
        p[c] = (uint8_t)((p[c] * (256 - a) + v * a + 128) >> 8);
    }
    p[3] = (uint8_t)((p[3] * (256 - a) + 255 * a + 128) >> 8);
}

static void draw_cloud(weather_draw_t *w, const scene_t *s)
{
    float k = w->k * s->cloud_k;
    for (int y = 0; y < w->px; y++) {
        uint8_t *p = w->front + (size_t)(y * w->px) * 4;
        float uy = (((float)y + .5f - w->ty) / w->k - s->cloud_y) / s->cloud_k;
        for (int x = 0; x < w->px; x++, p += 4) {
            float ux = (((float)x + .5f - w->tx) / w->k - s->cloud_x) / s->cloud_k;
            if (ux < 12 || ux > 55 || uy < 8 || uy > 52) {
                continue;
            }
            int front = cover(cloud_shape(ux, uy), k);
            if (front < 256) {   /* the small dark cloud behind */
                int back = cover(cloud_shape((ux - 14) / .7f, (uy + 6) / .7f), k * .7f);
                if (back > 0) {
                    over(p, s->cloud_dark, back);
                }
            }
            if (front > 0) {
                over(p, s->cloud_light, front);
            }
        }
    }
}

static void draw_moon(weather_draw_t *w, const scene_t *s, uint8_t *pixels, size_t stride)
{
    float k = w->k * s->moon_k;
    for (int y = 0; y < w->px; y++) {
        float uy = (((float)y + .5f - w->ty) / w->k - s->moon_y) / s->moon_k;
        for (int x = 0; x < w->px; x++) {
            float ux = (((float)x + .5f - w->tx) / w->k - s->moon_x) / s->moon_k;
            int a = cover(moon_shape(ux, uy), k);
            if (a == 0) {
                continue;
            }
            uint8_t *p = pixels + (size_t)y * stride + (size_t)x * 3;
            blend(p, MOON, a);
            int spot = cover(fmaxf(circle(ux, uy, 26, 34, 3.4f), circle(ux, uy, 34, 45, 2.4f)), k);
            blend(p, MOON_SPOT, spot * a / 256);
        }
    }
}

static void draw_bolt(const weather_draw_t *w, uint8_t *pixels, size_t stride, const part_t *p)
{
    weather_box_t b = part_box(p, w->px);
    float tall = (BOLT_BOTTOM - BOLT_TOP) / (p->by - p->ay);   /* the still one is shorter */
    for (int y = b.y0; y < b.y1; y++) {
        for (int x = b.x0; x < b.x1; x++) {
            float d = polygon(((float)x + .5f - w->tx) / w->k, BOLT_TOP + ((float)y + .5f - p->ay) * tall, BOLT, 6);
            blend(pixels + (size_t)y * stride + (size_t)x * 3, GOLD, cover(d, w->k) * p->opa / 256);
        }
    }
}

static void draw_front(const weather_draw_t *w, uint8_t *pixels, size_t stride, weather_box_t b)
{
    for (int y = b.y0; y < b.y1; y++) {
        const uint8_t *f = w->front + (size_t)(y * w->px + b.x0) * 4;
        uint8_t *p = pixels + (size_t)y * stride + (size_t)b.x0 * 3;
        for (int x = b.x0; x < b.x1; x++, f += 4, p += 3) {
            if (f[3] == 0) {
                continue;
            }
            int keep = 255 - f[3];
            if (keep == 0) {
                p[0] = f[0], p[1] = f[1], p[2] = f[2];
                continue;
            }
            for (int c = 0; c < 3; c++) {
                int v = f[c] + ((p[c] * keep + 127) / 255);
                p[c] = (uint8_t)(v > 255 ? 255 : v);
            }
        }
    }
}

/* ---------------------------------------------------------------- the scene at one moment */

/* 0..1, repeating every `period` ms */
static float phase(uint32_t ms, uint32_t period, uint32_t shift)
{
    return (float)((ms + shift) % period) / (float)period;
}

/* 0..1 and back, softly */
static float wave(uint32_t ms, uint32_t period, uint32_t shift)
{
    return .5f - .5f * cosf(TAU * phase(ms, period, shift));
}

/* Lightning: dark for two thirds of the time, on, a dip, on again, then it fades. */
static float flash(float v)
{
    static const float pt[][2] = {{0, 0}, {.68f, 0}, {.70f, 1}, {.74f, .15f}, {.77f, 1}, {.86f, .9f}, {.94f, 0}, {1, 0}};
    for (int i = 1; i < LEN(pt); i++) {
        if (v <= pt[i][0]) {
            return pt[i - 1][1] + (pt[i][1] - pt[i - 1][1]) * (v - pt[i - 1][0]) / (pt[i][0] - pt[i - 1][0]);
        }
    }
    return 0;
}

static void add(part_t *list, int *n, const weather_draw_t *w, float ax, float ay, float bx, float by, float r,
                uint32_t rgb, float opa)
{
    int o = (int)(opa * 256 + .5f);
    if (o > 0 && *n < PARTS_MAX) {
        list[(*n)++] = (part_t){ax * w->k + w->tx, ay * w->k + w->ty, bx * w->k + w->tx, by * w->k + w->ty, r * w->k,
                                rgb, o, false};
    }
}

/* Everything that moves, back to front. `still` is the resting pose with thicker parts, for small sizes. */
static int parts_at(const weather_draw_t *w, const scene_t *s, uint32_t ms, bool still, part_t *list)
{
    int n = 0;
    if (s->sun_r > 0) {
        float turn = still ? 0 : TAU * phase(ms, 48000, 0), from = s->sun_r + 5, to = from + s->sun_ray;
        float breath = still ? 1 : 1 + .06f * wave(ms, 5000, 0);
        for (int i = 0; i < 8; i++) {
            float c = cosf(turn + TAU / 8 * (float)i), v = sinf(turn + TAU / 8 * (float)i);
            add(list, &n, w, s->sun_x + c * from, s->sun_y + v * from, s->sun_x + c * to, s->sun_y + v * to,
                still ? 2.3f : 1.6f, GOLD, 1);
        }
        add(list, &n, w, s->sun_x, s->sun_y, s->sun_x, s->sun_y, s->sun_r * breath, GOLD, 1);
        add(list, &n, w, s->sun_x, s->sun_y, s->sun_x, s->sun_y, s->sun_r * breath * .6f, GOLD_LIGHT, 1);
    }
    for (int i = 0; i < s->star_count; i++) {
        const star_t *t = &s->stars[i];
        add(list, &n, w, t->x, t->y, t->x, t->y, still ? 2.6f : t->r, MIST,
            still ? 1 : .25f + .75f * wave(ms, 3600, t->shift));
    }
    if (s->fog) {
        float a = still ? 0 : 4 * wave(ms, 7000, 0) - 2, b = still ? 0 : 4 * wave(ms, 8600, 5000) - 2;
        add(list, &n, w, 14 + a, still ? STILL_FOG_1 : 48, 50 + a, still ? STILL_FOG_1 : 48, still ? 2.2f : 1.6f, FOG, 1);
        add(list, &n, w, 20 + b, still ? STILL_FOG_2 : 55, 54 + b, still ? STILL_FOG_2 : 55, still ? 2.2f : 1.6f, FOG, 1);
    }
    for (int i = 0; i < s->fall_count; i++) {
        const fall_t *f = &s->falls[i];
        if (still && f->opa < .7f) {
            continue;   /* no room for the far ones */
        }
        float v = still ? FALL_STILL : phase(ms, f->period, f->shift);
        float y = FALL_TOP + (FALL_END - FALL_TOP) * v;
        float opa = f->opa * clamp01((1 - v) / .3f), size = f->size * (still ? 1.5f : 1);
        if (f->kind == FALL_DROP) {
            float half = f->size * 1.7f, x = f->x - .35f * (y - 48);   /* it falls along its own slant */
            add(list, &n, w, x + .35f * half, y - half, x - .35f * half, y + half, size, CYAN, opa);
        } else {
            float x = f->x + (still ? 0 : 1.6f * sinf(TAU * (v + (float)i * .27f)));
            add(list, &n, w, x, y, x, y, size, MIST, opa);
        }
    }
    if (s->bolt) {
        float o = still ? 1 : flash(phase(ms, 3600, 0));
        add(list, &n, w, 27, BOLT_TOP, 41, still ? STILL_BOLT_BOTTOM : BOLT_BOTTOM, 0, GOLD, o);
        if (o > 0) {
            list[n - 1].bolt = true;
        }
    }
    return n;
}

static void draw_part(const weather_draw_t *w, uint8_t *pixels, size_t stride, const part_t *p)
{
    if (p->bolt) {
        draw_bolt(w, pixels, stride, p);
    } else {
        draw_line(pixels, stride, w->px, p);
    }
}

/* ---------------------------------------------------------------- fitting */

typedef struct {
    float x0, y0, x1, y1;
} extent_t;

static void grow(extent_t *e, float x0, float y0, float x1, float y1)
{
    e->x0 = fminf(e->x0, x0);
    e->y0 = fminf(e->y0, y0);
    e->x1 = fmaxf(e->x1, x1);
    e->y1 = fmaxf(e->y1, y1);
}

/* Scales the drawing until its longer side fills the picture, so every kind ends on the same edge. The still ones with
 * a cloud all have one scale instead. The large one is measured at rest and without the round ends of the rays, as the
 * mockup does; WEATHER_DRAW_MARGIN around it is for those ends, and the rest below it for what falls. */
static void fit(weather_draw_t *w, const scene_t *s, weather_align_t align, bool still)
{
    extent_t e = {1e9f, 1e9f, -1e9f, -1e9f};
    if (s->sun_r > 0) {
        float r = s->sun_r + 5 + s->sun_ray + (still ? 2.3f : 0);
        grow(&e, s->sun_x - r, s->sun_y - r, s->sun_x + r, s->sun_y + r);
    }
    if (s->moon) {   /* circle at (37, 32), radius 22, open to the right */
        grow(&e, s->moon_x + 15 * s->moon_k, s->moon_y + 10 * s->moon_k, s->moon_x + 54 * s->moon_k,
             s->moon_y + 54 * s->moon_k);
    }
    for (int i = 0; i < s->star_count; i++) {
        float r = still ? 2.6f : s->stars[i].r;
        grow(&e, s->stars[i].x - r, s->stars[i].y - r, s->stars[i].x + r, s->stars[i].y + r);
    }
    if (s->cloud) {
        grow(&e, s->cloud_x + 14 * s->cloud_k, s->cloud_y + 10.1f * s->cloud_k, s->cloud_x + 53 * s->cloud_k,
             s->cloud_y + 50 * s->cloud_k);
    }
    if (s->fog) {
        grow(&e, still ? 11.8f : 12.4f, 46, still ? 56.2f : 55.6f, still ? STILL_FOG_2 + 2.2f : 56.6f);
    }
    if (s->fall_count > 0) {
        grow(&e, 20, 44, 48, still ? 56 : s->fall_rest);
    }
    if (s->bolt) {
        grow(&e, 27, 44, 41, still ? STILL_BOLT_BOTTOM : BOLT_BOTTOM);
    }
    float edge = still ? 0 : (float)WEATHER_DRAW_MARGIN(w->px);
    float side = still ? (float)w->px : (float)WEATHER_DRAW_CONTENT(w->px), width = e.x1 - e.x0, height = e.y1 - e.y0;
    w->k = side / (still && s->cloud ? STILL_UNITS : fmaxf(width, height));
    float free_x = side - width * w->k;
    w->tx = edge + (align == WEATHER_ALIGN_LEFT ? 0 : align == WEATHER_ALIGN_RIGHT ? free_x : free_x / 2) - e.x0 * w->k;
    w->ty = edge + (side - height * w->k) / 2 - e.y0 * w->k;
}

/* ---------------------------------------------------------------- public */

size_t weather_draw_memory(int px)
{
    return (size_t)(px * px) * (3 + 3 + 4);
}

static const scene_t *scene_of(weather_glyph_t kind)
{
    return &SCENES[kind < WEATHER_GLYPH_COUNT ? kind : WEATHER_GLYPH_NONE];
}

/* The scene as the still picture draws it. */
static scene_t still_scene(weather_glyph_t kind)
{
    scene_t s = *scene_of(kind);
    if (s.cloud) {
        s.cloud_k = 1;
        s.cloud_y = STILL_CLOUD_Y;
    }
    if (s.cloud && (s.sun_r > 0 || s.moon)) {   /* to the right and down, to leave the sun or moon its corner */
        s.cloud_x = 0;
        s.cloud_y = 3;
    }
    return s;
}

uint32_t weather_draw_interval(weather_glyph_t kind)
{
    return scene_of(kind)->interval;
}

void weather_draw_begin(weather_draw_t *w, void *memory, int px, weather_glyph_t kind, weather_align_t align,
                        const uint8_t *background, size_t stride)
{
    const scene_t *s = scene_of(kind);
    size_t row = (size_t)px * 3, picture = row * (size_t)px;
    *w = (weather_draw_t){.kind = kind, .px = px, .k = 1, .has_front = s->cloud, .behind = memory,
                          .out = (uint8_t *)memory + picture, .front = (uint8_t *)memory + 2 * picture};
    for (int y = 0; y < px; y++) {
        memcpy(w->behind + (size_t)y * row, background + (size_t)y * stride, row);
    }
    if (kind != WEATHER_GLYPH_NONE && kind < WEATHER_GLYPH_COUNT) {
        fit(w, s, align, false);
        if (s->moon) {
            draw_moon(w, s, w->behind, row);
        }
        if (s->cloud) {
            memset(w->front, 0, (size_t)(px * px) * 4);
            draw_cloud(w, s);
        }
    }
}

weather_box_t weather_draw_frame(weather_draw_t *w, uint32_t ms)
{
    const scene_t *s = scene_of(w->kind);
    part_t parts[PARTS_MAX];
    int n = parts_at(w, s, ms, false, parts);
    size_t row = (size_t)w->px * 3;

    weather_box_t now = {0};
    for (int i = 0; i < n; i++) {
        now = box_union(now, part_box(&parts[i], w->px));
    }
    weather_box_t area = w->started ? box_union(now, w->last) : (weather_box_t){0, 0, w->px, w->px};
    w->started = true;
    w->last = now;
    if (area.x1 <= area.x0 || area.y1 <= area.y0) {
        return (weather_box_t){0};
    }

    /* Put back what was behind, draw the parts, lay the cloud over them. */
    for (int y = area.y0; y < area.y1; y++) {
        size_t at = (size_t)y * row + (size_t)area.x0 * 3;
        memcpy(w->out + at, w->behind + at, (size_t)(area.x1 - area.x0) * 3);
    }
    for (int i = 0; i < n; i++) {
        draw_part(w, w->out, row, &parts[i]);
    }
    if (w->has_front) {
        draw_front(w, w->out, row, area);
    }
    return area;
}

void weather_draw_still(void *memory, int px, weather_glyph_t kind, uint8_t *pixels, size_t stride)
{
    if (kind == WEATHER_GLYPH_NONE || kind >= WEATHER_GLYPH_COUNT) {
        return;
    }
    const scene_t scene = still_scene(kind), *s = &scene;
    weather_draw_t w = {.kind = kind, .px = px, .front = memory};
    fit(&w, s, WEATHER_ALIGN_CENTER, true);
    if (s->moon) {
        draw_moon(&w, s, pixels, stride);
    }
    part_t parts[PARTS_MAX];
    int n = parts_at(&w, s, 0, true, parts);
    for (int i = 0; i < n; i++) {
        draw_part(&w, pixels, stride, &parts[i]);
    }
    if (s->cloud) {
        memset(w.front, 0, (size_t)(px * px) * 4);
        draw_cloud(&w, s);
        draw_front(&w, pixels, stride, (weather_box_t){0, 0, px, px});
    }
}
