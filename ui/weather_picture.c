#include "weather_picture.h"

/* The moment a still picture shows: drops and flakes are spread out and the lightning is on. */
#define STILL_MS 2590

typedef struct {
    weather_draw_t  draw;
    weather_align_t align;
    int             px;
    void           *memory;
    lv_image_dsc_t  image;
    lv_timer_t     *timer;
    uint32_t        start;
} picture_t;

static void free_cb(lv_event_t *e)
{
    picture_t *p = lv_event_get_user_data(e);
    lv_timer_delete(p->timer);
    lv_free(p->memory);
    lv_free(p);
}

static void timer_cb(lv_timer_t *timer)
{
    lv_obj_t *obj = lv_timer_get_user_data(timer);
    if (!lv_obj_is_visible(obj)) {
        return;
    }
    picture_t *p = lv_obj_get_user_data(obj);
    weather_box_t b = weather_draw_frame(&p->draw, lv_tick_elaps(p->start));
    if (b.x1 <= b.x0) {
        return;
    }
    lv_area_t at;
    lv_obj_get_coords(obj, &at);
    lv_area_t area = {at.x1 + b.x0, at.y1 + b.y0, at.x1 + b.x1 - 1, at.y1 + b.y1 - 1};
    lv_obj_invalidate_area(obj, &area);
}

lv_obj_t *weather_picture_create(lv_obj_t *parent, int px, weather_align_t align)
{
    picture_t *p = lv_malloc_zeroed(sizeof *p);
    void *memory = lv_malloc(weather_draw_memory(px));
    if (p == nullptr || memory == nullptr) {
        lv_free(p);
        lv_free(memory);
        return nullptr;
    }
    lv_obj_t *obj = lv_image_create(parent);
    lv_obj_set_size(obj, px, px);
    lv_obj_set_hidden(obj, true);
    p->px = px;
    p->align = align;
    p->memory = memory;
    p->timer = lv_timer_create(timer_cb, 50, obj);
    lv_timer_pause(p->timer);
    lv_obj_set_user_data(obj, p);
    lv_obj_add_event_cb(obj, free_cb, LV_EVENT_DELETE, p);
    return obj;
}

void weather_picture_set(lv_obj_t *obj, weather_glyph_t kind, const uint8_t *background, size_t stride, bool animate)
{
    picture_t *p = lv_obj_get_user_data(obj);
    uint32_t interval = weather_draw_interval(kind);
    lv_timer_pause(p->timer);
    lv_obj_set_hidden(obj, kind == WEATHER_GLYPH_NONE);
    if (kind == WEATHER_GLYPH_NONE) {
        return;
    }
    weather_draw_begin(&p->draw, p->memory, p->px, kind, p->align, background, stride);
    weather_draw_frame(&p->draw, animate ? 0 : STILL_MS);
    p->image = (lv_image_dsc_t){
        .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB888, .w = (uint32_t)p->px,
                   .h = (uint32_t)p->px, .stride = (uint32_t)p->px * 3},
        .data_size = (uint32_t)(p->px * p->px * 3),
        .data = p->draw.out,
    };
    lv_image_set_src(obj, &p->image);
    lv_obj_invalidate(obj);
    if (animate && interval > 0) {
        p->start = lv_tick_get();
        lv_timer_set_period(p->timer, interval);
        lv_timer_resume(p->timer);
    }
}
