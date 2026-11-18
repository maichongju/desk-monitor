#include "glyph.h"


typedef struct {
    lv_obj_t           *obj;
    const glyph_part_t *part;
} part_state_t;

typedef struct {
    part_state_t   parts[GLYPH_MAX_PARTS];
    weather_glyph_t shown;
    bool           animated;
    bool           has_shown;
} glyph_state_t;

static void state_free_cb(lv_event_t *e)
{
    glyph_state_t *st = lv_event_get_user_data(e);
    /* The animations are keyed by the part states inside `st`, not by an object, so deleting the glyph does not stop
     * them: one left running would write through freed memory. */
    for (int i = 0; i < GLYPH_MAX_PARTS; i++) {
        lv_anim_delete(&st->parts[i], nullptr);
    }
    lv_free(st);
}

/* Opacity 0..255 for a value `v` (0..1000) of a falling drop: in over the first fifth, out over the last quarter. */
static int fall_opa(int v)
{
    if (v < 200) {
        return v * 255 / 200;
    }
    if (v < 750) {
        return 255;
    }
    return (1000 - v) * 255 / 250;
}

/* The lightning flickers: off, on at 70 percent, a dip, on again, then fades out. */
static int flash_opa(int v)
{
    if (v < 680) {
        return 0;
    }
    if (v < 700) {
        return (v - 680) * 255 / 20;
    }
    if (v < 740) {
        return 255 - (v - 700) * 215 / 40;
    }
    if (v < 770) {
        return 40 + (v - 740) * 215 / 30;
    }
    if (v < 860) {
        return 255 - (v - 770) * 25 / 90;
    }
    if (v < 940) {
        return 230 - (v - 860) * 230 / 80;
    }
    return 0;
}

static void exec_drift(void *var, int32_t v)
{
    part_state_t *s = var;
    lv_obj_set_style_translate_x(s->obj, (int32_t)(v * s->part->amplitude / 1000), 0);   /* v in -1000..1000 */
}

static void exec_spin(void *var, int32_t v)
{
    lv_image_set_rotation(((part_state_t *)var)->obj, v);
}

static void exec_pulse(void *var, int32_t v)
{
    lv_image_set_scale(((part_state_t *)var)->obj, (uint32_t)v);
}

static void exec_twinkle(void *var, int32_t v)
{
    lv_obj_set_style_opa(((part_state_t *)var)->obj, (lv_opa_t)v, 0);
}

static void exec_fall(void *var, int32_t v)
{
    part_state_t *s = var;
    int amp = s->part->amplitude;   /* 7 drawing units, the whole fall */
    lv_obj_set_style_translate_y(s->obj, (int32_t)(-amp * 2 / 7 + amp * v / 1000), 0);
    lv_obj_set_style_opa(s->obj, (lv_opa_t)fall_opa(v), 0);
}

static void exec_snow(void *var, int32_t v)
{
    part_state_t *s = var;
    int amp = s->part->amplitude;
    int sway = v < 500 ? 2 * v / 500 : 2 - 4 * (v - 500) / 500;   /* drawing units, scaled below */
    lv_obj_set_style_translate_y(s->obj, (int32_t)(-amp * 2 / 7 + amp * v / 1000), 0);
    lv_obj_set_style_translate_x(s->obj, (int32_t)(sway * amp / 7), 0);
    lv_obj_set_style_opa(s->obj, (lv_opa_t)fall_opa(v), 0);
}

static void exec_flash(void *var, int32_t v)
{
    lv_obj_set_style_opa(((part_state_t *)var)->obj, (lv_opa_t)flash_opa(v), 0);
}

static void start(part_state_t *s, lv_anim_exec_xcb_t exec, int32_t from, int32_t to, uint32_t ms,
                  bool reverse, lv_anim_path_cb_t path)
{
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, s);
    lv_anim_set_exec_cb(&a, exec);
    lv_anim_set_values(&a, from, to);
    lv_anim_set_duration(&a, ms);
    if (reverse) {
        lv_anim_set_reverse_duration(&a, ms);
    }
    lv_anim_set_delay(&a, s->part->delay_ms);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_set_path_cb(&a, path);
    lv_anim_start(&a);
}

static void reset_part(part_state_t *s)
{
    lv_anim_delete(s, nullptr);
    lv_obj_set_style_translate_x(s->obj, 0, 0);
    lv_obj_set_style_translate_y(s->obj, 0, 0);
    lv_obj_set_style_opa(s->obj, LV_OPA_COVER, 0);
    lv_image_set_rotation(s->obj, 0);
    lv_image_set_scale(s->obj, 256);
}

static void animate_part(part_state_t *s)
{
    switch (s->part->anim) {
    case GLYPH_ANIM_DRIFT:
        start(s, exec_drift, -1000, 1000, 3500, true, lv_anim_path_ease_in_out);
        break;
    case GLYPH_ANIM_SPIN:
        start(s, exec_spin, 0, 3600, 48'000, false, lv_anim_path_linear);
        break;
    case GLYPH_ANIM_PULSE:
        start(s, exec_pulse, 256, 271, 2500, true, lv_anim_path_ease_in_out);
        break;
    case GLYPH_ANIM_TWINKLE:
        start(s, exec_twinkle, 64, 255, 1800, true, lv_anim_path_ease_in_out);
        break;
    case GLYPH_ANIM_FALL:
        start(s, exec_fall, 0, 1000, 1800, false, lv_anim_path_linear);
        break;
    case GLYPH_ANIM_SNOW:
        start(s, exec_snow, 0, 1000, 3400, false, lv_anim_path_linear);
        break;
    case GLYPH_ANIM_FLASH:
        start(s, exec_flash, 0, 1000, 3600, false, lv_anim_path_linear);
        break;
    case GLYPH_ANIM_NONE:
        break;
    }
}

lv_obj_t *glyph_create(lv_obj_t *parent)
{
    lv_obj_t *box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, GLYPH_LARGE_PX, GLYPH_LARGE_PX);
    lv_obj_set_scrollable(box, false);
    glyph_state_t *st = lv_malloc_zeroed(sizeof *st);
    lv_obj_set_user_data(box, st);
    lv_obj_add_event_cb(box, state_free_cb, LV_EVENT_DELETE, st);
    for (int i = 0; i < GLYPH_MAX_PARTS; i++) {
        lv_obj_t *img = lv_image_create(box);
        lv_obj_set_hidden(img, true);
        st->parts[i].obj = img;
    }
    return box;
}

void glyph_set(lv_obj_t *box, weather_glyph_t id, bool animate)
{
    glyph_state_t *st = lv_obj_get_user_data(box);
    if (id >= WEATHER_GLYPH_COUNT) {
        id = WEATHER_GLYPH_NONE;
    }
    if (st->has_shown && st->shown == id && st->animated == animate) {
        return;
    }
    st->has_shown = true;
    st->shown = id;
    st->animated = animate;
    const glyph_art_t *art = &glyph_large[id];
    for (int i = 0; i < GLYPH_MAX_PARTS; i++) {
        part_state_t *s = &st->parts[i];
        reset_part(s);
        if (i >= art->count) {
            lv_obj_set_hidden(s->obj, true);
            continue;
        }
        s->part = &art->parts[i];
        lv_image_set_src(s->obj, s->part->img);
        lv_obj_set_style_image_recolor(s->obj, lv_color_hex(s->part->tint), 0);
        lv_obj_set_style_image_recolor_opa(s->obj, s->part->tint ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        lv_obj_set_pos(s->obj, s->part->x, s->part->y);
        lv_image_set_pivot(s->obj, s->part->pivot_x, s->part->pivot_y);
        lv_obj_set_hidden(s->obj, false);
        if (animate) {
            animate_part(s);
        }
    }
}

lv_obj_t *glyph_small_create(lv_obj_t *parent, int px)
{
    lv_obj_t *img = lv_image_create(parent);
    lv_obj_set_size(img, px, px);
    return img;
}

void glyph_small_set(lv_obj_t *image, int px, weather_glyph_t id)
{
    const lv_image_dsc_t *const *table = px == GLYPH_HOUR_PX ? glyph_hour : glyph_day;
    if (id == WEATHER_GLYPH_NONE || id >= WEATHER_GLYPH_COUNT || table[id] == nullptr) {
        lv_obj_set_style_opa(image, LV_OPA_TRANSP, 0);
        return;
    }
    lv_obj_set_style_opa(image, LV_OPA_COVER, 0);
    lv_image_set_src(image, table[id]);
}
