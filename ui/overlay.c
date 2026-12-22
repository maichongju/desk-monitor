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
