/* The picture of the plate on the Printer page. The PNG is decoded once, shrunk to the size it is shown at and kept; a new
 * layout, a dimmed page or another print only mixes that copy with the block behind it. */
#include "printer_blocks.h"

#include "lvgl_private.h"   /* the decoder's arguments: a decoded PNG of 1 MB must not stay in LVGL's image cache */
#include "overlay.h"

constexpr int SIDE = 264;
constexpr int PNG_SIDE_MAX = 1024;      /* a larger picture would take more than 4 MB while it is decoded */
constexpr float FAINT = .35f;
constexpr uint32_t RETRY_MS = 30'000;   /* when there was no memory to decode it */

typedef struct {
    overlay_t over;                     /* first: overlay.h frees the whole */
} view_t;

static struct {
    const plate_pic_t *source;
    uint32_t           version;
    bool               tried;           /* this version was decoded, or cannot be */
    bool               no_memory;       /* it was not, for lack of memory: it is tried again */
    uint32_t           failed_at;
    uint8_t           *small;           /* SIDE x SIDE x 4: blue, green, red (times alpha) and alpha; stays for good */
    bool               have;
    printer_canvas_t  *c;
    int                x, y;
    view_t            *view;            /* nullptr until there is a picture */
    bool               faint;
} pic;

/* ---- the kept copy ---- */

/* The average of the pixels of `from` under a square of the small picture, `step` wide. */
static void average(const lv_draw_buf_t *from, float x0, float y0, float step, uint8_t out[4])
{
    int w = from->header.w, h = from->header.h;
    float x1 = LV_MIN(x0 + step, (float)w), y1 = LV_MIN(y0 + step, (float)h);
    float sum[4] = {}, all = 0;
    for (int y = (int)y0; y < h && (float)y < y1; y++) {
        const uint8_t *row = from->data + (size_t)y * from->header.stride;
        float share_y = LV_MIN((float)y + 1, y1) - LV_MAX((float)y, y0);
        for (int x = (int)x0; x < w && (float)x < x1; x++) {
            const uint8_t *p = row + x * 4;
            float share = share_y * (LV_MIN((float)x + 1, x1) - LV_MAX((float)x, x0)), alpha = share * (float)p[3];
            all += share;
            sum[3] += alpha;
            for (int i = 0; i < 3; i++) {
                sum[i] += alpha * (float)p[i] / 255;
            }
        }
    }
    for (int i = 0; i < 4 && all > 0; i++) {
        out[i] = (uint8_t)LV_MIN(sum[i] / all + .5f, 255.0f);
    }
}

static void shrink(const lv_draw_buf_t *from)
{
    int w = from->header.w, h = from->header.h;
    float step = (float)LV_MAX(w, h) / (float)SIDE;
    int out_w = (int)((float)w / step), out_h = (int)((float)h / step);
    int left = (SIDE - out_w) / 2, top = (SIDE - out_h) / 2;
    lv_memzero(pic.small, SIDE * SIDE * 4);
    for (int y = 0; y < out_h; y++) {
        for (int x = 0; x < out_w; x++) {
            average(from, (float)x * step, (float)y * step, step, pic.small + ((top + y) * SIDE + left + x) * 4);
        }
    }
}

/* Whether decoding a `w` x `h` picture finds its memory: about three times the decoded picture, in three pieces. */
static bool have_room(uint32_t w, uint32_t h)
{
    void *piece[3] = {};
    bool  room = true;
    for (int i = 0; i < 3 && room; i++) {
        piece[i] = lv_malloc((size_t)w * h * 4);
        room = piece[i] != nullptr;
    }
    for (int i = 0; i < 3; i++) {
        lv_free(piece[i]);
    }
    return room;
}

static bool decode(const uint8_t *png, size_t len)
{
    lv_image_dsc_t file = {.header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RAW},
                           .data_size = (uint32_t)len, .data = png};
    lv_image_header_t info;
    bool fits = lv_image_decoder_get_info(&file, &info) == LV_RESULT_OK && info.w > 0 && info.h > 0 &&
                info.w <= PNG_SIDE_MAX && info.h <= PNG_SIDE_MAX;
    lv_image_header_cache_drop(&file);   /* it is remembered by the address of `file` */
    if (!fits) {
        return false;
    }
    if (pic.small == nullptr) {
        pic.small = lv_malloc(SIDE * SIDE * 4);
    }
    if (pic.small == nullptr || !have_room(info.w, info.h)) {
        pic.no_memory = true;
        pic.failed_at = lv_tick_get();
        return false;
    }
    lv_image_decoder_dsc_t open;
    const lv_image_decoder_args_t args = {.no_cache = true};
    if (lv_image_decoder_open(&open, &file, &args) != LV_RESULT_OK) {
        return false;
    }
    bool good = open.decoded != nullptr && open.decoded->header.cf == LV_COLOR_FORMAT_ARGB8888;
    if (good) {
        shrink(open.decoded);
    }
    lv_image_decoder_close(&open);
    lv_image_header_cache_drop(&file);
    return good;
}

/* ---- on the page ---- */

static void draw(void)
{
    overlay_t *o = &pic.view->over;
    float strength = pic.faint ? FAINT : 1;
    overlay_begin(o);
    const uint8_t *from = pic.small;
    for (uint8_t *p = o->pixels, *end = p + SIDE * SIDE * 3; p < end; p += 3, from += 4) {
        if (from[3] == 0) {
            continue;
        }
        float keep = 1 - strength * (float)from[3] / 255;
        const uint8_t back[3] = {STYLE_BACKGROUND.blue, STYLE_BACKGROUND.green, STYLE_BACKGROUND.red};
        for (int i = 0; i < 3; i++) {
            float color = (float)from[i];
            if (pic.c->old) {   /* as style_dim() does */
                color = (color + (float)back[i] * (float)from[3] / 255) / 2;
            }
            p[i] = (uint8_t)((float)p[i] * keep + color * strength + .5f);
        }
    }
    overlay_end(o);
}

static void redraw_cb(lv_event_t *e)
{
    (void)e;
    if (pic.view != nullptr && pic.have) {
        draw();
    }
}

void printer_picture_set_source(const plate_pic_t *source)
{
    pic.source = source;
    pic.tried = false;
}

void printer_picture_build(printer_canvas_t *c, layout_rect_t at)
{
    pic.c = c;
    pic.x = at.x + (at.w - SIDE) / 2;
    pic.y = at.y + (at.h - SIDE) / 2 - 2;
    pic.view = nullptr;   /* went with the old layout */
}

bool printer_picture_refresh(bool faint)
{
    size_t len = 0;
    uint32_t version = 0;
    const uint8_t *png = pic.source != nullptr ? plate_pic_get(pic.source, &len, &version) : nullptr;
    bool changed = !pic.tried || version != pic.version || (pic.no_memory && lv_tick_elaps(pic.failed_at) >= RETRY_MS);
    if (changed) {
        pic.tried = true;
        pic.no_memory = false;
        pic.version = version;
        pic.have = png != nullptr && decode(png, len);
    }
    if (pic.have && pic.view == nullptr) {
        pic.view = lv_malloc_zeroed(sizeof *pic.view);
        if (pic.view != nullptr && !overlay_init(&pic.view->over, pic.c->page, pic.x, pic.y, SIDE, SIDE, redraw_cb)) {
            lv_free(pic.view);
            pic.view = nullptr;
        }
        pic.faint = !faint;   /* draw it now */
    }
    if (pic.view == nullptr) {
        return false;
    }
    if (pic.have && (changed || faint != pic.faint)) {
        pic.faint = faint;
        draw();
    }
    if (lv_obj_is_hidden(pic.view->over.obj) == pic.have) {
        lv_obj_set_hidden(pic.view->over.obj, !pic.have);
    }
    return pic.have;
}
