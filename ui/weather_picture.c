#include "weather_picture.h"

#include "block.h"
#include "overlay.h"

#include <string.h>

/* The moment a still picture shows: drops and flakes are spread out and the lightning is on. */
#define STILL_MS 2590

block_look_t weather_block_look(weather_glyph_t kind, bool dark)
{
    switch (kind) {
    case WEATHER_GLYPH_NONE:
    case WEATHER_GLYPH_COUNT:
        return BLOCK_UNKNOWN;
    case WEATHER_GLYPH_DRIZZLE:
    case WEATHER_GLYPH_RAIN:
    case WEATHER_GLYPH_STORM:
    case WEATHER_GLYPH_SLEET:   /* freezing rain */
        return BLOCK_RAIN;
    case WEATHER_GLYPH_SNOW:
    case WEATHER_GLYPH_FOG:
        return BLOCK_SNOW;
    case WEATHER_GLYPH_CLEAR_NIGHT:
    case WEATHER_GLYPH_PARTLY_NIGHT:
        return BLOCK_NIGHT;
    case WEATHER_GLYPH_OVERCAST:
        return dark ? BLOCK_NIGHT : BLOCK_SNOW;
    case WEATHER_GLYPH_CLEAR_DAY:
    case WEATHER_GLYPH_PARTLY_DAY:
        break;
    }
    return dark ? BLOCK_NIGHT : BLOCK_SUN;
}

/* Old data: half the picture, half what lies under it. */
static void dim(uint8_t *pixels, const uint8_t *under, size_t bytes)
{
    for (size_t i = 0; i < bytes; i++) {
        pixels[i] = (uint8_t)((pixels[i] + under[i]) / 2);
    }
}

/* ---- the large one ---- */

typedef struct {
    weather_draw_t  draw;
    weather_align_t align;
    int             px;
    weather_glyph_t kind;
    bool            old;
    uint8_t        *memory;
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

/* Composes the picture over what lies under it now. */
static void compose(lv_obj_t *obj, picture_t *p)
{
    size_t bytes = (size_t)(p->px * p->px) * 3;
    uint8_t *under = p->memory + weather_draw_memory(p->px);
    block_copy_under(obj, p->px, p->px, under);
    weather_draw_begin(&p->draw, p->memory, p->px, p->kind, p->align, under, (size_t)p->px * 3);
    weather_draw_frame(&p->draw, p->old ? STILL_MS : lv_tick_elaps(p->start));
    if (p->old) {
        dim(p->draw.out, under, bytes);
    }
    p->image = (lv_image_dsc_t){
        .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB888, .w = (uint32_t)p->px,
                   .h = (uint32_t)p->px, .stride = (uint32_t)p->px * 3},
        .data_size = (uint32_t)bytes,
        .data = p->draw.out,
    };
    lv_image_set_src(obj, &p->image);
    lv_obj_invalidate(obj);
}

static void redraw_cb(lv_event_t *e)
{
    picture_t *p = lv_event_get_user_data(e);
    if (p->kind != WEATHER_GLYPH_NONE) {
        compose(lv_event_get_target_obj(e), p);
    }
}

lv_obj_t *weather_picture_create(lv_obj_t *parent, int x, int y, int px, weather_align_t align)
{
    picture_t *p = lv_malloc_zeroed(sizeof *p);
    uint8_t *memory = lv_malloc(weather_draw_memory(px) + (size_t)(px * px) * 3);   /* and what lies under it */
    if (p == nullptr || memory == nullptr) {
        lv_free(p);
        lv_free(memory);
        return nullptr;
    }
    lv_obj_t *obj = lv_image_create(parent);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, px, px);
    lv_obj_set_hidden(obj, true);
    p->px = px;
    p->align = align;
    p->memory = memory;
    p->kind = WEATHER_GLYPH_NONE;
    p->timer = lv_timer_create(timer_cb, 50, obj);
    lv_timer_pause(p->timer);
    lv_obj_set_user_data(obj, p);
    lv_obj_add_event_cb(obj, redraw_cb, block_event_changed(), p);
    lv_obj_add_event_cb(obj, free_cb, LV_EVENT_DELETE, p);
    return obj;
}

void weather_picture_set(lv_obj_t *obj, weather_glyph_t kind, bool old)
{
    picture_t *p = lv_obj_get_user_data(obj);
    if (kind == p->kind && old == p->old) {
        return;
    }
    p->kind = kind;
    p->old = old;
    lv_timer_pause(p->timer);
    lv_obj_set_hidden(obj, kind == WEATHER_GLYPH_NONE);
    if (kind == WEATHER_GLYPH_NONE) {
        return;
    }
    p->start = lv_tick_get();
    compose(obj, p);
    uint32_t interval = weather_draw_interval(kind);
    if (!old && interval > 0) {
        lv_timer_set_period(p->timer, interval);
        lv_timer_resume(p->timer);
    }
}

/* ---- the still ones ---- */

typedef struct {
    overlay_t       over;   /* first: overlay.h frees the whole */
    weather_glyph_t kind;
    bool            old;
} still_t;

static void compose_still(still_t *s)
{
    overlay_t *o = &s->over;
    size_t bytes = (size_t)(o->w * o->h) * 3;
    uint8_t *memory = lv_malloc(weather_draw_memory(o->w) + bytes);   /* only when the weather or its block changes */
    if (memory == nullptr) {
        return;
    }
    uint8_t *under = memory + weather_draw_memory(o->w);
    overlay_begin(o);
    memcpy(under, o->pixels, bytes);
    weather_draw_still(memory, o->w, s->kind, o->pixels, (size_t)o->w * 3);
    if (s->old) {
        dim(o->pixels, under, bytes);
    }
    lv_free(memory);
    overlay_end(o);
}

static void redraw_still_cb(lv_event_t *e)
{
    still_t *s = lv_event_get_user_data(e);
    if (s->kind != WEATHER_GLYPH_NONE) {
        compose_still(s);
    }
}

lv_obj_t *weather_still_create(lv_obj_t *parent, int x, int y, int px)
{
    still_t *s = lv_malloc_zeroed(sizeof *s);
    if (s == nullptr) {
        return nullptr;
    }
    if (!overlay_init(&s->over, parent, x, y, px, px, redraw_still_cb)) {
        lv_free(s);
        return nullptr;
    }
    s->kind = WEATHER_GLYPH_NONE;
    lv_obj_set_hidden(s->over.obj, true);
    return s->over.obj;
}

void weather_still_set(lv_obj_t *obj, weather_glyph_t kind, bool old)
{
    still_t *s = lv_obj_get_user_data(obj);
    if (kind == s->kind && old == s->old) {
        return;
    }
    s->kind = kind;
    s->old = old;
    lv_obj_set_hidden(obj, kind == WEATHER_GLYPH_NONE);
    if (kind != WEATHER_GLYPH_NONE) {
        compose_still(s);
    }
}
