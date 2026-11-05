#include "dev_page.h"

#include <stdio.h>

#include "layout.h"
#include "system/devstats.h"
#include "system/sysview.h"
#include "theme.h"

/* Four blocks like the System page: 282 px wide, 20 px of air between them. */
constexpr int BLOCK_Y = LAYOUT_EDGE;
constexpr int BLOCK_W = 282;
constexpr int BLOCK_STEP = 302;
constexpr int HEAD_H = 30;
constexpr int HERO_Y = 44;
constexpr int GRAPH_Y = 190;
constexpr int GRAPH_H = 150;
constexpr int NOTE_Y = 356;

typedef enum : uint8_t { BLK_FPS, BLK_FRAME, BLK_HEAP, BLK_UPTIME, BLK_COUNT } block_t;

/* The numbers a graph draws, oldest first; the newest sits at the right edge. */
typedef struct {
    float      v[DEV_HISTORY_LEN];
    int        count;
    float      hi;             /* the value at the top; the bottom is 0 */
    lv_color_t color;
} graph_t;

static struct {
    lv_obj_t *root;
    lv_obj_t *num[BLK_COUNT], *unit[BLK_COUNT], *note[BLK_COUNT];
    lv_obj_t *graph[BLK_COUNT];
    graph_t   data[BLK_COUNT];
    uint16_t  version;
    bool      have;
    dev_rec_t rec;
} dp;

static lv_obj_t *box(lv_obj_t *parent, int x, int y, int w, int h)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_clickable(o, false);
    lv_obj_set_scrollable(o, false);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    return o;
}

static lv_obj_t *text(lv_obj_t *parent, const lv_font_t *font, lv_color_t color, const char *s)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_label_set_text(l, s);
    return l;
}

/* A faint base line and the history as a 3 px line with round ends, like the System page's trends. */
static void graph_draw(lv_event_t *e)
{
    const graph_t *g = lv_event_get_user_data(e);
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(lv_event_get_target_obj(e), &a);
    int w = (int)lv_area_get_width(&a);
    int top = (int)a.y1 + 2, bottom = (int)a.y2 - 2;

    lv_draw_line_dsc_t base;
    lv_draw_line_dsc_init(&base);
    base.color = COL_LINE;
    base.width = 2;
    base.p1 = (lv_point_precise_t){(lv_value_precise_t)a.x1, (lv_value_precise_t)(a.y2 - 1)};
    base.p2 = (lv_point_precise_t){(lv_value_precise_t)a.x2, (lv_value_precise_t)(a.y2 - 1)};
    lv_draw_line(layer, &base);
    if (g->count < 2 || g->hi <= 0.0f) {
        return;
    }
    int missing = DEV_HISTORY_LEN - g->count;   /* a young history starts part way across */
    for (int j = 0; j + 1 < g->count; j++) {
        float a0 = g->v[j] > g->hi ? g->hi : g->v[j], a1 = g->v[j + 1] > g->hi ? g->hi : g->v[j + 1];
        lv_draw_line_dsc_t d;
        lv_draw_line_dsc_init(&d);
        d.color = g->color;
        d.width = 3;
        d.round_start = d.round_end = true;
        d.p1 = (lv_point_precise_t){
            (lv_value_precise_t)((int)a.x1 + (missing + j) * (w - 1) / (DEV_HISTORY_LEN - 1)),
            (lv_value_precise_t)(bottom - (int)(a0 / g->hi * (float)(bottom - top) + 0.5f))};
        d.p2 = (lv_point_precise_t){
            (lv_value_precise_t)((int)a.x1 + (missing + j + 1) * (w - 1) / (DEV_HISTORY_LEN - 1)),
            (lv_value_precise_t)(bottom - (int)(a1 / g->hi * (float)(bottom - top) + 0.5f))};
        lv_draw_line(layer, &d);
    }
}

static void build_block(lv_obj_t *parent, block_t b, const char *name, icon_t ic, const char *unit, bool with_graph,
                        lv_color_t color)
{
    lv_obj_t *blk = box(parent, LAYOUT_MARGIN + b * BLOCK_STEP, BLOCK_Y, BLOCK_W, LAYOUT_CONTENT_H);

    lv_obj_t *img = lv_image_create(blk);
    lv_image_set_src(img, icons_24[ic]);
    lv_obj_set_style_image_recolor(img, COL_DIM, 0);
    lv_obj_set_style_image_recolor_opa(img, LV_OPA_COVER, 0);
    lv_obj_set_pos(img, 0, (HEAD_H - 24) / 2);
    lv_obj_t *label = text(blk, FONT_TEXT, COL_DIM, name);
    lv_obj_set_pos(label, 32, (HEAD_H - lv_font_get_line_height(FONT_TEXT)) / 2);

    lv_obj_t *row = box(blk, 0, HERO_Y, BLOCK_W, lv_font_get_line_height(FONT_HERO));
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    lv_obj_set_style_pad_column(row, 6, 0);
    dp.num[b] = text(row, FONT_HERO, COL_TEXT, "--");
    lv_obj_set_style_text_letter_space(dp.num[b], -4, 0);
    dp.unit[b] = text(row, FONT_LABEL, COL_DIM, unit);
    lv_obj_set_style_translate_y(dp.unit[b], -(FONT_HERO->base_line - FONT_LABEL->base_line), 0);   /* unit on the digits' baseline */

    if (with_graph) {
        dp.data[b] = (graph_t){.color = color};
        dp.graph[b] = box(blk, 0, GRAPH_Y, BLOCK_W, GRAPH_H);
        lv_obj_add_event_cb(dp.graph[b], graph_draw, LV_EVENT_DRAW_MAIN, &dp.data[b]);
    }
    dp.note[b] = text(blk, FONT_LABEL, COL_DIM, "");
    lv_obj_set_pos(dp.note[b], 0, NOTE_Y);
}

void dev_page_build(lv_obj_t *tile)
{
    dp.root = box(tile, 0, LAYOUT_BAR_H, LAYOUT_SCREEN_W, LAYOUT_AREA_H);
    build_block(dp.root, BLK_FPS, "Frames", ICON_SPEED, "fps", true, COL_COOL);
    build_block(dp.root, BLK_FRAME, "Slowest frame", ICON_CLOCK, "ms", true, COL_WARN);
    build_block(dp.root, BLK_HEAP, "Free memory", ICON_MEM, "MB", true, COL_COOL);
    build_block(dp.root, BLK_UPTIME, "Uptime", ICON_INFO, "", false, COL_COOL);
    lv_obj_set_style_text_font(dp.num[BLK_UPTIME], FONT_DATE, 0);   /* letters and digits; the hero size is digits only and too wide */
    lv_obj_set_style_text_letter_space(dp.num[BLK_UPTIME], 0, 0);
    lv_label_set_text(dp.note[BLK_UPTIME], "Developer build");
}

/* ---- refresh ---- */

static void load_graph(block_t b, const uint16_t *hist, float scale, float min_hi)
{
    graph_t *g = &dp.data[b];
    g->count = dp.rec.count;
    float top = 0.0f;
    for (int j = 0; j < g->count; j++) {
        g->v[j] = (float)hist[j] * scale;
        if (g->v[j] > top) {
            top = g->v[j];
        }
    }
    g->hi = top * 1.15f > min_hi ? top * 1.15f : min_hi;   /* a little air; never so low that idle fills the box */
    lv_obj_invalidate(dp.graph[b]);
}

static void set_uptime(char *buf, size_t n, uint32_t s)
{
    if (s >= 3600) {
        snprintf(buf, n, "%uh %02um", (unsigned)(s / 3600), (unsigned)(s % 3600 / 60));
    } else {
        snprintf(buf, n, "%um %02us", (unsigned)(s / 60), (unsigned)(s % 60));
    }
}

static void show(const dev_rec_t *r)
{
    char s[32];
    snprintf(s, sizeof s, "%u", (unsigned)r->fps);
    lv_label_set_text(dp.num[BLK_FPS], s);
    load_graph(BLK_FPS, r->fps_hist, 1.0f, 60.0f);
    lv_label_set_text(dp.note[BLK_FPS], r->fps == 0 ? "Idle: nothing changed on screen" : "");

    snprintf(s, sizeof s, "%u", (unsigned)(r->frame_max_us / 1000));
    lv_label_set_text(dp.num[BLK_FRAME], s);
    load_graph(BLK_FRAME, r->frame_max_hist, 0.1f, 16.0f);   /* history is in 100 us steps; graph reads ms */
    snprintf(s, sizeof s, "Average %u.%u ms", (unsigned)(r->frame_avg_us / 1000), (unsigned)(r->frame_avg_us % 1000 / 100));
    lv_label_set_text(dp.note[BLK_FRAME], r->fps == 0 ? "" : s);

    if (r->heap_free > 0) {
        char mb[16], low[32];
        sysview_fmt_amount(mb, sizeof mb, (float)r->heap_free / (1024.0f * 1024.0f));
        lv_label_set_text(dp.num[BLK_HEAP], mb);
        sysview_fmt_amount(low, sizeof low, (float)r->heap_min / (1024.0f * 1024.0f));
        snprintf(s, sizeof s, "Lowest %s MB", low);
        lv_label_set_text(dp.note[BLK_HEAP], s);
        load_graph(BLK_HEAP, r->heap_hist_kb, 1.0f / 1024.0f, 1.0f);
    } else {
        lv_label_set_text(dp.num[BLK_HEAP], "--");
        lv_label_set_text(dp.note[BLK_HEAP], "Not measured here");
        dp.data[BLK_HEAP].count = 0;
        lv_obj_invalidate(dp.graph[BLK_HEAP]);
    }

    set_uptime(s, sizeof s, r->uptime_s);
    lv_label_set_text(dp.num[BLK_UPTIME], s);
}

void dev_page_refresh(const store_t *store, uint32_t now_ms)
{
    store_info_t info;
    if (!store_info(store, STORE_DEV, now_ms, &info) || info.src == SRC_NONE) {
        return;
    }
    if (dp.have && info.version == dp.version) {
        return;
    }
    if (!store_read(store, STORE_DEV, &dp.rec, sizeof dp.rec, now_ms, &info)) {
        return;
    }
    dp.have = true;
    dp.version = info.version;
    show(&dp.rec);
}
