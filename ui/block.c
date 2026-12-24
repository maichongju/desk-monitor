#define LOG_TAG "block"

#include "block.h"

#include "base/logger.h"
#include "overlay.h"
#include "page_pool.h"
#include "style.h"

#include <string.h>

/* A look: the shading from top to bottom, the 1 px edge and its lighter top. */
typedef struct {
    uint32_t top, bottom, edge, edge_top;
    uint8_t  fill_opa, edge_opa, edge_top_opa;
    bool     dashed;
} look_t;

#define OPA_40 102   /* the sides of a weather block */
#define OPA_11 28

static const look_t LOOKS[BLOCK_LOOK_COUNT] = {
    [BLOCK_NORMAL] = {0x20222C, 0x14151B, 0x2A2D38, 0x454A59, 255, 255, 255},
    [BLOCK_CHOSEN] = {0x343847, 0x343847, 0x6B7288, 0x6B7288, 255, 255, 255},
    [BLOCK_FLAT] = {0x14151B, 0x14151B, 0x2A2D38, 0x454A59, 255, 255, 255},
    [BLOCK_LIT] = {0x3D3159, 0x1C1829, 0x6D5A9C, 0xA48FD8, 255, 255, 255},
    [BLOCK_WARNING] = {0x4D2C1D, 0x22160F, 0xA05C38, 0xE08A58, 255, 255, 255},
    [BLOCK_FOCUS_UP] = {0x2F5FB0, 0x1B2F5A, 0x5F8FE0, 0x9CC2FF, 255, 255, 255},
    [BLOCK_SNOW] = {0x46587C, 0x1D2434, 0x6F86B4, 0x6F86B4, 255, OPA_40, 255},
    [BLOCK_RAIN] = {0x2F5478, 0x17222F, 0x5A8AB8, 0x5A8AB8, 255, OPA_40, 255},
    [BLOCK_SUN] = {0x2F74C4, 0x1A2F55, 0x7DB4F0, 0x7DB4F0, 255, OPA_40, 255},
    [BLOCK_NIGHT] = {0x37356B, 0x191930, 0x6A68AD, 0x6A68AD, 255, OPA_40, 255},
    [BLOCK_UNKNOWN] = {0x2C2F3B, 0x171920, 0x6B7288, 0x6B7288, 255, OPA_40, 255},
    [BLOCK_ADD] = {0, 0, 0x4A4F60, 0x4A4F60, 0, 255, 255, true},
    [BLOCK_MENU] = {0x22252F, 0x22252F, 0x4D5264, 0x4D5264, 255, 255, 255},
    [BLOCK_MENU_TILE] = {0x31343F, 0x31343F, 0, 0, 255, 0, 0},
    [BLOCK_MENU_FOCUS] = {0x2C4F8C, 0x1D2F55, 0, 0, 255, 0, 0},
    [BLOCK_SHAPE] = {0x2B2E3A, 0x2B2E3A, 0, 0, 255, 0, 0},
    [BLOCK_SHAPE_WEATHER] = {0xFFFFFF, 0xFFFFFF, 0, 0, OPA_11, 0, 0},
    [BLOCK_HERE] = {0x30333F, 0x30333F, 0x4D5264, 0x4D5264, 255, 255, 255},
};

constexpr int STRIDE = LAYOUT_SCREEN_W * 3;
/* Backgrounds there are: the page on screen and the two beside it, so that the pictures of a slide need none drawn
 * again. Each takes 1.7 MB, so there is not one for every page. */
constexpr int BUFFERS = 3;

typedef struct {
    lv_obj_t      *obj;
    uint8_t       *pixels;   /* a buffer of the pool while the page holds one, else nullptr */
    lv_image_dsc_t image;
    block_t        blocks[BLOCK_MAX];
    size_t         count;
} page_t;

/* Taken once, for good: freeing and taking 1.7 MB again and again would break the memory into pieces. */
static struct {
    page_pool_t pool;
    uint8_t    *buf[BUFFERS];
} backs;

/* ---- drawing ---- */

static lv_color_t shade(uint32_t hex, bool dim)
{
    lv_color_t c = lv_color_hex(hex);
    return dim ? style_dim(c, STYLE_BACKGROUND) : c;
}

/* A dash of 3 px and a gap of 3 px along the edge. */
static bool on_dash(const block_t *b, float x, float y)
{
    float w = b->at.w, h = b->at.h, r = b->radius, along;
    bool  corner = (x < r || x > w - r) && (y < r || y > h - r);
    if (corner) {
        along = r * atan2f(fabsf(y - h / 2) - (h / 2 - r), fabsf(x - w / 2) - (w / 2 - r));
    } else {
        along = y < 1.0f || y > h - 1.0f ? x : y;
    }
    return fmodf(along + 600.0f, 6.0f) < 3.0f;
}

/* One pixel of the edge or a corner; x and y are its middle, from the block's top left. */
static void draw_edge_pixel(uint8_t *p, const block_t *b, const look_t *k, lv_color_t fill, float x, float y)
{
    float r = b->radius;
    float d = overlay_box_distance(x, y, b->at.w, b->at.h, r);
    float outer = overlay_cover(d);
    if (outer <= 0.0f) {
        return;
    }
    float edge = 1.0f - overlay_cover(d + 1.0f);
    /* The light of the top edge ends half way round the corner. */
    float up = r - y, side = fabsf(x - b->at.w / 2.0f) - (b->at.w / 2.0f - r);
    float top = up <= 0.0f ? 0.0f : side <= 0.0f ? (y < 1.0f ? 1.0f : 0.0f) : LV_CLAMP(0.0f, 0.5f + (up - side) / 6.0f, 1.0f);
    float opa = (k->edge_opa + (k->edge_top_opa - k->edge_opa) * top) / 255.0f;
    if (k->dashed && !on_dash(b, x, y)) {
        opa = 0.0f;
    }
    float edge_part = edge * opa, fill_part = k->fill_opa / 255.0f * (1.0f - edge_part), all = edge_part + fill_part;
    if (all <= 0.0f) {
        return;
    }
    lv_color_t line = overlay_ramp(shade(k->edge, b->dim), shade(k->edge_top, b->dim), top);
    overlay_mix(p, overlay_ramp(fill, line, edge_part / all), outer * all);
}

/* `count` pixels of one colour: a few by hand, the rest copied from those, which is much faster. */
static void fill_run(uint8_t *p, int count, lv_color_t c)
{
    constexpr int STEP_MAX = 256;   /* what is copied stays in the processor's fast memory */
    int done = LV_CLAMP(0, count, 8);
    for (int i = 0; i < done; i++) {
        p[i * 3] = c.blue;
        p[i * 3 + 1] = c.green;
        p[i * 3 + 2] = c.red;
    }
    while (done < count) {
        int n = LV_MIN(LV_MIN(done, count - done), STEP_MAX);
        memcpy(p + done * 3, p, (size_t)n * 3);
        done += n;
    }
}

/* Where the pixel at (x, y) lies in a picture whose first pixel is that of (ox, oy). */
typedef struct {
    uint8_t *pixels;
    int      stride, ox, oy;
} target_t;

static uint8_t *pixel_at(const target_t *to, int x, int y)
{
    return to->pixels + (y - to->oy) * to->stride + (x - to->ox) * 3;
}

/* How far in from the sides of a block its plain fill starts in a corner row, `up` above (or below) where the corner
 * ends: further in than the arc by more than a pixel and a half, a pixel is what an inner one is, without the maths. */
static int corner_inset(const block_t *b, int r, float up)
{
    float clear = (float)b->radius - 1.6f;
    if (2 * b->radius > b->at.w || 2 * b->radius > b->at.h || clear <= up) {
        return r;
    }
    return LV_CLAMP(1, (int)ceilf((float)b->radius - 0.5f - sqrtf(clear * clear - up * up)), r);
}

/* The top or bottom row of a block. Along its straight part every pixel is worked out the same, so one that lies on the
 * same colour as the one before is copied from it. */
static void draw_edge_row(const target_t *to, const block_t *b, const look_t *k, lv_color_t fill, int y, int x0, int x1, int r)
{
    uint8_t under[3] = {}, result[3] = {};
    bool    have = false;
    for (int x = x0; x <= x1; x++) {
        int      col = x - b->at.x;
        uint8_t *p = pixel_at(to, x, y);
        bool     straight = !k->dashed && col >= r && col < b->at.w - r;
        if (straight && have && memcmp(p, under, 3) == 0) {
            memcpy(p, result, 3);
            continue;
        }
        if (straight) {
            memcpy(under, p, 3);
        }
        draw_edge_pixel(p, b, k, fill, (float)col + 0.5f, (float)(y - b->at.y) + 0.5f);
        if (straight) {
            memcpy(result, p, 3);
            have = true;
        }
    }
}

/* Draws the part of `b` that lies in `clip`. */
static void draw_block(const target_t *to, const block_t *b, const lv_area_t *clip)
{
    const look_t *k = &LOOKS[b->look];
    int x0 = LV_MAX(b->at.x, clip->x1), x1 = LV_MIN(b->at.x + b->at.w - 1, clip->x2);
    int y0 = LV_MAX(b->at.y, clip->y1), y1 = LV_MIN(b->at.y + b->at.h - 1, clip->y2);
    int r = LV_MAX(b->radius, 1);
    lv_color_t top = shade(k->top, b->dim), bottom = shade(k->bottom, b->dim);
    for (int y = y0; y <= y1; y++) {
        int row = y - b->at.y;
        lv_color_t fill = overlay_ramp(top, bottom, ((float)row - 0.5f) / (float)LV_MAX(b->at.h - 2, 1));
        if (row == 0 || row == b->at.h - 1) {
            draw_edge_row(to, b, k, fill, y, x0, x1, r);
            continue;
        }
        /* The columns first to last - 1 are inside: no edge and no arc there. */
        int inset = 1;
        if (row < r || row >= b->at.h - r) {
            float middle = (float)row + 0.5f;
            inset = corner_inset(b, r, row < r ? (float)b->radius - middle : middle - (float)(b->at.h - b->radius));
        }
        int first = LV_CLAMP(x0, b->at.x + inset, x1 + 1);
        int last = LV_CLAMP(first, b->at.x + b->at.w - inset, x1 + 1);
        for (int x = x0; x < first; x++) {
            draw_edge_pixel(pixel_at(to, x, y), b, k, fill, (float)(x - b->at.x) + 0.5f, (float)row + 0.5f);
        }
        if (k->fill_opa == 255) {
            fill_run(pixel_at(to, first, y), last - first, fill);
        } else if (k->fill_opa > 0) {
            for (int x = first; x < last; x++) {
                overlay_mix(pixel_at(to, x, y), fill, k->fill_opa / 255.0f);
            }
        }
        for (int x = last; x <= x1; x++) {
            draw_edge_pixel(pixel_at(to, x, y), b, k, fill, (float)(x - b->at.x) + 0.5f, (float)row + 0.5f);
        }
    }
}

static bool area_of(const layout_rect_t *at, lv_area_t *out)
{
    *out = (lv_area_t){LV_MAX(at->x, 0), LV_MAX(at->y, 0), LV_MIN(at->x + at->w, LAYOUT_SCREEN_W) - 1,
                       LV_MIN(at->y + at->h, LAYOUT_SCREEN_H) - 1};
    return out->x1 <= out->x2 && out->y1 <= out->y2;
}

static bool overlap(const lv_area_t *a, const lv_area_t *b)
{
    return a->x1 <= b->x2 && b->x1 <= a->x2 && a->y1 <= b->y2 && b->y1 <= a->y2;
}

static void tell_children(lv_obj_t *obj, const lv_area_t *changed)
{
    for (uint32_t i = 0; i < lv_obj_get_child_count(obj); i++) {
        lv_obj_t *child = lv_obj_get_child(obj, (int32_t)i);
        lv_area_t at;
        lv_obj_get_coords(child, &at);
        if (overlap(&at, changed)) {
            lv_obj_send_event(child, block_event_changed(), nullptr);
        }
        tell_children(child, changed);
    }
}

/* The part of a block that overwrites whatever lies there: every row between its corners, inside the edge. */
static bool solid_of(const block_t *b, lv_area_t *out)
{
    int r = LV_MAX(b->radius, 1);
    *out = (lv_area_t){b->at.x + 1, b->at.y + r, b->at.x + b->at.w - 2, b->at.y + b->at.h - r - 1};
    return LOOKS[b->look].fill_opa == 255 && out->x1 <= out->x2 && out->y1 <= out->y2;
}

/* The background in `area`, leaving out what the blocks will overwrite anyway. */
static void draw_background(const page_t *p, const target_t *to, const lv_area_t *area)
{
    lv_area_t solid[BLOCK_MAX];
    size_t    n = 0;
    for (size_t i = 0; i < p->count; i++) {
        n += solid_of(&p->blocks[i], &solid[n]) && overlap(&solid[n], area) ? 1 : 0;
    }
    for (int y = area->y1; y <= area->y2; y++) {
        for (int x = area->x1; x <= area->x2;) {
            int end = x, next = area->x2 + 1;
            for (size_t i = 0; i < n; i++) {
                if (y < solid[i].y1 || y > solid[i].y2 || solid[i].x2 < x) {
                    continue;
                }
                if (solid[i].x1 <= x) {
                    end = LV_MAX(end, solid[i].x2 + 1);
                } else {
                    next = LV_MIN(next, solid[i].x1);
                }
            }
            if (end == x) {
                fill_run(pixel_at(to, x, y), next - x, STYLE_BACKGROUND);
                end = next;
            }
            x = end;
        }
    }
}

/* Draws everything in `area`, which is in the target: the background, then the blocks that reach into it. */
static void draw_area(const page_t *p, const target_t *to, const lv_area_t *area)
{
    draw_background(p, to, area);
    for (size_t i = 0; i < p->count; i++) {
        lv_area_t at;
        if (area_of(&p->blocks[i].at, &at) && overlap(&at, area)) {
            draw_block(to, &p->blocks[i], area);
        }
    }
}

/* Draws `area` of the page into its background, which it must hold. */
static void draw_own(const page_t *p, const lv_area_t *area)
{
    draw_area(p, &(target_t){p->pixels, STRIDE, 0, 0}, area);
}

void block_picture(block_look_t look, int w, int h, int radius, uint8_t *pixels)
{
    const page_t none = {};
    const target_t to = {pixels, w * 3, 0, 0};
    const lv_area_t all = {0, 0, w - 1, h - 1};
    draw_area(&none, &to, &all);
    const block_t block = {.at = {0, 0, (int16_t)w, (int16_t)h}, .look = look, .radius = (uint8_t)radius};
    draw_block(&to, &block, &all);
}

/* ---- the backgrounds ---- */

/* Gives the page a background, drawn from its blocks, if it holds none. A page on screen keeps its own: the buffer
 * comes from the one that was needed longest ago among those not to be seen. */
static void hold_back(page_t *p)
{
    unsigned keep = 0;
    for (int i = 0; i < backs.pool.count; i++) {
        const page_t *other = backs.pool.owner[i];
        if (other != nullptr && lv_obj_is_visible(other->obj)) {
            keep |= 1u << i;
        }
    }
    const void *lost = nullptr;
    int slot = page_pool_take(&backs.pool, p, keep, &lost);
    if (lost != nullptr) {
        page_t *from = (page_t *)lost;
        from->pixels = nullptr;
        from->image.data = nullptr;
    }
    if (p->pixels != nullptr || slot < 0) {
        return;
    }
    uint32_t start = lv_tick_get();
    p->pixels = backs.buf[slot];
    p->image.data = p->pixels;
    draw_own(p, &(lv_area_t){0, 0, LAYOUT_SCREEN_W - 1, LAYOUT_SCREEN_H - 1});
    LOG_D("a background of %u blocks drawn in %u ms", (unsigned)p->count, (unsigned)lv_tick_elaps(start));
}

/* Before the page is drawn anywhere, on the screen or into a picture of it. */
static void draw_began(lv_event_t *e)
{
    hold_back(lv_event_get_user_data(e));
}

static bool take_backs(void)
{
    if (backs.pool.count == BUFFERS) {
        return true;
    }
    for (int i = 0; i < BUFFERS; i++) {
        backs.buf[i] = lv_malloc((size_t)STRIDE * LAYOUT_SCREEN_H);
        if (backs.buf[i] == nullptr) {
            while (i-- > 0) {
                lv_free(backs.buf[i]);
            }
            return false;
        }
    }
    page_pool_init(&backs.pool, BUFFERS);
    return true;
}

/* ---- the page ---- */

bool block_page_ready(lv_obj_t *obj)
{
    for (uint32_t i = 0; i < lv_obj_get_child_count(obj) && !lv_obj_is_state_user_1(obj); i++) {
        lv_obj_t *child = lv_obj_get_child(obj, (int32_t)i);
        obj = lv_obj_is_state_user_1(child) ? child : obj;
    }
    if (!lv_obj_is_state_user_1(obj)) {
        return false;
    }
    page_t *p = lv_obj_get_user_data(obj);
    bool    had = p->pixels != nullptr;
    hold_back(p);
    return !had;
}

static void free_cb(lv_event_t *e)
{
    page_t *p = lv_event_get_user_data(e);
    page_pool_drop(&backs.pool, p);
    lv_free(p);
}

lv_obj_t *block_page_create(lv_obj_t *parent)
{
    page_t *p = lv_malloc_zeroed(sizeof *p);
    if (p == nullptr || !take_backs()) {
        lv_free(p);
        return nullptr;
    }
    p->image = (lv_image_dsc_t){
        .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB888, .w = LAYOUT_SCREEN_W, .h = LAYOUT_SCREEN_H,
                   .stride = STRIDE},
        .data_size = STRIDE * LAYOUT_SCREEN_H,
    };
    lv_obj_t *obj = lv_image_create(parent);
    p->obj = obj;
    lv_obj_set_size(obj, LAYOUT_SCREEN_W, LAYOUT_SCREEN_H);
    lv_obj_set_state_user_1(obj, true);   /* marks a page, so a part on it can find it; no style uses this state */
    lv_obj_set_scrollable(obj, false);
    lv_obj_set_user_data(obj, p);
    lv_obj_add_event_cb(obj, draw_began, LV_EVENT_DRAW_MAIN_BEGIN, p);
    lv_obj_add_event_cb(obj, free_cb, LV_EVENT_DELETE, p);
    p->image.data = backs.buf[0];   /* LVGL takes a picture only with pixels; draw_began() gives the page its own */
    lv_image_set_src(obj, &p->image);
    p->image.data = nullptr;
    return obj;
}

static bool same_place(const block_t *a, const block_t *b)
{
    return a->at.x == b->at.x && a->at.y == b->at.y && a->at.w == b->at.w && a->at.h == b->at.h;
}

static bool same(const block_t *a, const block_t *b)
{
    return same_place(a, b) && a->look == b->look && a->radius == b->radius && a->dim == b->dim;
}

static void include(lv_area_t *all, const layout_rect_t *rect)
{
    lv_area_t at;
    if (area_of(rect, &at)) {
        *all = (lv_area_t){LV_MIN(all->x1, at.x1), LV_MIN(all->y1, at.y1), LV_MAX(all->x2, at.x2), LV_MAX(all->y2, at.y2)};
    }
}

static void redraw(lv_obj_t *obj, page_t *p, const lv_area_t *area)
{
    if (p->pixels != nullptr) {   /* one without draws it all when it is next drawn */
        draw_own(p, area);
    }
    lv_area_t page, on_screen = *area;
    lv_obj_get_coords(obj, &page);
    lv_area_move(&on_screen, page.x1, page.y1);
    lv_obj_invalidate_area(obj, &on_screen);
    tell_children(obj, &on_screen);
}

void block_page_set(lv_obj_t *obj, const block_t *blocks, size_t count)
{
    page_t *p = lv_obj_get_user_data(obj);
    LV_ASSERT_MSG(count <= BLOCK_MAX, "too many blocks on a page");
    count = LV_MIN(count, (size_t)BLOCK_MAX);
    bool moved = count != p->count;
    bool changed[BLOCK_MAX] = {};
    lv_area_t all = {LAYOUT_SCREEN_W, LAYOUT_SCREEN_H, -1, -1};   /* around every changed block, where it was and where it is */
    for (size_t i = 0; i < LV_MAX(count, p->count); i++) {
        bool now = i < count, before = i < p->count;
        changed[i] = !now || !before || !same(&blocks[i], &p->blocks[i]);
        moved = moved || !same_place(&blocks[i], &p->blocks[i]);
        if (changed[i] && now) {
            include(&all, &blocks[i].at);
        }
        if (changed[i] && before) {
            include(&all, &p->blocks[i].at);
        }
    }
    memcpy(p->blocks, blocks, count * sizeof *blocks);
    p->count = count;
    lv_obj_update_layout(obj);
    if (moved) {
        if (all.x1 <= all.x2) {
            redraw(obj, p, &all);
        }
        return;
    }
    for (size_t i = 0; i < count; i++) {
        lv_area_t at;
        if (changed[i] && area_of(&blocks[i].at, &at)) {
            redraw(obj, p, &at);
        }
    }
}

lv_obj_t *block_create(lv_obj_t *parent, layout_rect_t at, block_look_t look, int radius)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_set_scrollable(obj, false);
    lv_obj_set_pos(obj, at.x, at.y);
    lv_obj_set_size(obj, at.w, at.h);
    lv_obj_set_style_radius(obj, radius, 0);
    block_set_look(obj, look);
    return obj;
}

void block_set_look(lv_obj_t *obj, block_look_t look)
{
    const look_t *k = &LOOKS[look];
    lv_obj_set_style_bg_color(obj, lv_color_hex(k->top), 0);
    lv_obj_set_style_bg_grad_color(obj, lv_color_hex(k->bottom), 0);
    lv_obj_set_style_bg_grad_dir(obj, k->top == k->bottom ? LV_GRAD_DIR_NONE : LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(obj, k->fill_opa, 0);
    lv_obj_set_style_outline_color(obj, lv_color_hex(k->edge), 0);   /* inside the edge: an outline does not move the children */
    lv_obj_set_style_outline_pad(obj, -1, 0);
    lv_obj_set_style_outline_width(obj, k->edge_opa > 0 ? 1 : 0, 0);
}

void block_copy_under(lv_obj_t *obj, int w, int h, uint8_t *out)
{
    lv_obj_t *page = lv_obj_get_parent(obj);
    while (page != nullptr && !lv_obj_is_state_user_1(page)) {
        page = lv_obj_get_parent(page);
    }
    LV_ASSERT_MSG(page != nullptr, "this part must lie on a block page");
    const page_t *p = lv_obj_get_user_data(page);
    lv_obj_update_layout(obj);
    lv_area_t at, origin;
    lv_obj_get_coords(obj, &at);
    lv_obj_get_coords(page, &origin);
    int x = at.x1 - origin.x1, y = at.y1 - origin.y1;
    LV_ASSERT_MSG(x >= 0 && y >= 0 && x + w <= LAYOUT_SCREEN_W && y + h <= LAYOUT_SCREEN_H, "this part reaches past the page");
    if (p->pixels == nullptr) {   /* from the blocks, which gives the same pixels */
        draw_area(p, &(target_t){out, w * 3, x, y}, &(lv_area_t){x, y, x + w - 1, y + h - 1});
        return;
    }
    for (int row = 0; row < h; row++) {
        memcpy(out + (size_t)row * (size_t)w * 3, p->pixels + (y + row) * STRIDE + x * 3, (size_t)w * 3);
    }
}

lv_event_code_t block_event_changed(void)
{
    static uint32_t id;
    if (id == 0) {
        id = lv_event_register_id();
    }
    return (lv_event_code_t)id;
}
