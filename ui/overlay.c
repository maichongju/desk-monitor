#include "overlay.h"

#include "block.h"
#include "style.h"

static void free_cb(lv_event_t *e)
{
    overlay_t *o = lv_event_get_user_data(e);
    lv_free(o->pixels);
    lv_free(o);
}

bool overlay_init(overlay_t *o, lv_obj_t *parent, int x, int y, int w, int h, lv_event_cb_t redraw)
{
    o->w = w;
    o->h = h;
    o->pixels = lv_malloc((size_t)(w * h * 3));
    if (o->pixels == nullptr) {
        return false;
    }
    o->image = (lv_image_dsc_t){
        .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB888, .w = (uint32_t)w, .h = (uint32_t)h,
                   .stride = (uint32_t)w * 3},
        .data_size = (uint32_t)(w * h * 3),
        .data = o->pixels,
    };
    o->obj = lv_image_create(parent);
    lv_obj_set_pos(o->obj, x, y);
    lv_obj_set_size(o->obj, w, h);
    lv_obj_set_user_data(o->obj, o);
    lv_obj_add_event_cb(o->obj, redraw, block_event_changed(), o);
    lv_obj_add_event_cb(o->obj, free_cb, LV_EVENT_DELETE, o);
    return true;
}

void overlay_begin(overlay_t *o)
{
    block_copy_under(o->obj, o->w, o->h, o->pixels);
}

void overlay_end(overlay_t *o)
{
    if (lv_image_get_src(o->obj) != &o->image) {
        lv_image_set_src(o->obj, &o->image);
    }
    lv_obj_invalidate(o->obj);
}

/* The pieces of the line, each from column i to the next, that can touch column `x`. */
static int first_piece(int x, float reach)
{
    return LV_MAX(x - (int)reach - 1, 0);
}

static int last_piece(int w, int x, float reach)
{
    return LV_MIN(x + (int)reach, w - 2);
}

void overlay_line_rows(const float *line, int w, int h, int x, float reach, int *y0, int *y1)
{
    float top = INFINITY, bottom = -INFINITY;
    for (int i = first_piece(x, reach); i <= last_piece(w, x, reach); i++) {
        if (!isnan(line[i]) && !isnan(line[i + 1])) {
            top = LV_MIN(top, LV_MIN(line[i], line[i + 1]));
            bottom = LV_MAX(bottom, LV_MAX(line[i], line[i + 1]));
        }
    }
    *y0 = 0;
    *y1 = -1;
    if (top <= bottom) {
        *y0 = LV_MAX((int)(top - reach), 0);
        *y1 = LV_MIN((int)(bottom + reach), h - 1);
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

float overlay_line_distance(const float *line, int w, int x, int y, float reach)
{
    float near = INFINITY;
    for (int i = first_piece(x, reach); i <= last_piece(w, x, reach); i++) {
        if (!isnan(line[i]) && !isnan(line[i + 1])) {
            near = LV_MIN(near, piece_distance2(line, i, (float)x + .5f, (float)y + .5f));
        }
    }
    return sqrtf(near);
}
