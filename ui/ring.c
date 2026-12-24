#include "ring.h"

#include "overlay.h"

constexpr float WIDTH = 15;
constexpr float GLOW = 26;
#define GLOW_OPA  .22f
#define TRACK_OPA .13f
#define TAU       6.2831853f

typedef struct {
    overlay_t    over;    /* first: overlay.h frees the whole */
    float        share;   /* negative before the first ring_set() */
    style_ramp_t color;
    bool         dim;
} ring_t;

static void draw(ring_t *r)
{
    overlay_t *o = &r->over;
    lv_color_t back = STYLE_BACKGROUND;
    lv_color_t track = r->dim ? style_dim(STYLE_TEXT, back) : STYLE_TEXT;
    style_ramp_t ramp = r->dim ? style_dim_ramp(r->color, back) : r->color;
    float middle = (float)o->w / 2, radius = middle - GLOW / 2, end = r->share * TAU;
    float end_x = radius * sinf(end), end_y = -radius * cosf(end);
    overlay_begin(o);
    for (int y = 0; y < o->h; y++) {
        lv_color_t color = overlay_ramp(ramp.from, ramp.to, 0.5f - ((float)y + .5f - middle) / (2 * radius));
        for (int x = 0; x < o->w; x++) {
            float dx = (float)x + .5f - middle, dy = (float)y + .5f - middle;
            float off = fabsf(hypotf(dx, dy) - radius);   /* from the middle of the ring's width */
            if (off > GLOW / 2 + 1) {
                continue;
            }
            uint8_t *p = o->pixels + (y * o->w + x) * 3;
            overlay_mix(p, track, overlay_cover(off - WIDTH / 2) * TRACK_OPA);
            if (r->share <= 0) {
                continue;
            }
            float angle = atan2f(dx, -dy);
            if (angle < 0) {
                angle += TAU;
            }
            if (angle > end) {   /* past the filled part: only its round ends reach here */
                off = LV_MIN(hypotf(dx, dy + radius), hypotf(dx - end_x, dy - end_y));
            }
            overlay_mix(p, color, overlay_cover(off - GLOW / 2) * GLOW_OPA);
            overlay_mix(p, color, overlay_cover(off - WIDTH / 2));
        }
    }
    overlay_end(o);
}

static void redraw_cb(lv_event_t *e)
{
    ring_t *r = lv_event_get_user_data(e);
    if (r->share >= 0) {
        draw(r);
    }
}

lv_obj_t *ring_create(lv_obj_t *parent, int x, int y, int size)
{
    ring_t *r = lv_malloc_zeroed(sizeof *r);
    if (r == nullptr) {
        return nullptr;
    }
    if (!overlay_init(&r->over, parent, x, y, size, size, redraw_cb)) {
        lv_free(r);
        return nullptr;
    }
    r->share = -1;
    return r->over.obj;
}

void ring_set(lv_obj_t *ring, float share, style_ramp_t color, bool dim)
{
    ring_t *r = lv_obj_get_user_data(ring);
    share = LV_CLAMP(0.0f, share, 1.0f);
    if (share == r->share && dim == r->dim && lv_color_eq(color.from, r->color.from) && lv_color_eq(color.to, r->color.to)) {
        return;
    }
    r->share = share;
    r->color = color;
    r->dim = dim;
    draw(r);
}
