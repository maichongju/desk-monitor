#include "system_page.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "records.h"
#include "shell.h"
#include "system/sysview.h"
#include "theme.h"
#include "layout.h"
#include "weather/weather.h"

/* Geometry inside the tile. The root is the LAYOUT_SCREEN_W x 412 area under the top bar. The page is an 8 x 4 grid of 151 x 94
 * cells; each of the four columns is 2 cells wide, with 20 px of air on its right, so its content is 282 px wide. */
constexpr int BLOCK_Y = LAYOUT_EDGE;               /* 10 px above and below, like Settings */
constexpr int BLOCK_W = 282;
constexpr int BLOCK_H = LAYOUT_CONTENT_H;
constexpr int BLOCK_STEP = 302;
constexpr int HEAD_H = 30;                /* icon and name */
constexpr int RING_SIZE = 244;            /* outer diameter: room for three digits of the 112 px hero font */
constexpr int RING_WIDTH = 12;
constexpr int RING_CY = 168;
constexpr int BAR_LABEL_CY = 316;
constexpr int BAR_Y = 334;
constexpr int BAR_H = 6;
constexpr int CHIPS_Y = 362;              /* the chips end on the block's bottom edge */
constexpr int CHIPS_H = 30;
constexpr int DISK_ROW_H = 90;
constexpr int DISK_SHOWN = 4;
constexpr lv_opa_t STALE_OPA = LV_OPA_50;

/* Trends view: CPU and GPU are wide blocks (2 columns by 2 cells) stacked on the left. Text on the left, 60 s graph on
 * the right, 34 px under the header like the mockup. */
constexpr int TREND_W = 2 * BLOCK_W + (BLOCK_STEP - BLOCK_W);
constexpr int TREND_H = 186;
constexpr int TREND_TEXT_W = 270;
constexpr int TREND_GRAPH_X = TREND_TEXT_W + 22;
constexpr int GRAPH_Y = 34;
constexpr int TREND_HERO_CY = 80;         /* middle of the big digits */

/* Network block (Columns view). */
constexpr int NET_HERO_CY = 84;
constexpr int NET_GRAPH_Y = 148;
constexpr int NET_GRAPH_H = CHIPS_Y - 16 - NET_GRAPH_Y;

typedef enum : uint8_t { SLOT_CPU, SLOT_GPU, SLOT_MEM, SLOT_FOURTH, SLOT_COUNT } slot_t;

/* What the page shows is one of these; a change redraws every block. */
typedef enum : uint8_t { MODE_COLUMNS, MODE_TRENDS, MODE_NONE = 0xFF } layout_mode_t;

/* What a slot can show. The ids are stored in the settings (sys.c0.. and sys.t2, sys.t3). */
typedef enum : uint8_t {
    C_CPU, C_GPU, C_MEM, C_DISKS,
    C_NET,                  /* download trend, upload and ping as numbers */
    C_CPU_NUM, C_GPU_NUM, C_MEM_NUM,
    C_NET_NUM,              /* download, upload and ping as numbers */
    C_NET_LINES,            /* one graph with a line for each rate */
    C_COUNT, C_NONE = 0xFF
} content_t;

/* What a content is about: a slot offers a subject in any of its looks, and a subject shows once on a page. */
typedef enum : uint8_t { SUBJ_CPU, SUBJ_GPU, SUBJ_MEM, SUBJ_DISKS, SUBJ_NET } subject_t;
static const subject_t SUBJECT[C_COUNT] = {
    [C_CPU] = SUBJ_CPU,   [C_GPU] = SUBJ_GPU,   [C_MEM] = SUBJ_MEM,      [C_DISKS] = SUBJ_DISKS, [C_NET] = SUBJ_NET,
    [C_CPU_NUM] = SUBJ_CPU, [C_GPU_NUM] = SUBJ_GPU, [C_MEM_NUM] = SUBJ_MEM, [C_NET_NUM] = SUBJ_NET, [C_NET_LINES] = SUBJ_NET,
};

/* Edit mode (docs/mockups/system.html): the outline of a slot sits 10 px outside its content; the picker takes the
 * half of the page that is not being edited. */
constexpr int OUTLINE_PAD_X = 10;
constexpr int OUTLINE_Y = BLOCK_Y - 4;
constexpr int OUTLINE_W = 296;
constexpr int PICK_W = 2 * BLOCK_STEP - 20;      /* two columns wide: 584 */
constexpr int PICK_GAP = 14;
constexpr int PICK_TILE_H = 112;

/* What one ring column shows. Everything is optional and a missing value drops its part, never shows 0. */
typedef struct {
    bool       have;
    icon_t     icon;
    const char *name;
    int        pct;
    uint8_t    level;
    bool       has_bar;
    icon_t     bar_icon;
    char       bar_text[40];
    int        bar_pct;
    bool       has_temp, fahrenheit;
    int        temp;                 /* degrees as shown */
    uint8_t    temp_level;
    bool       has_clock;
    int        clock_x10;            /* GHz times ten */
    bool       has_free;
    char       free_text[16];
} gauge_t;

typedef struct {
    uint8_t count;
    struct {
        char    id[8];
        int     pct;
        uint8_t level;
        char    cap[28];
    } d[TELEMETRY_DISKS_MAX];
} disks_t;

typedef struct {
    bool has_up, has_ping;
    bool have;
    char name[TELEMETRY_NAME_MAX];
    char down[16];
    char up[16];
    int  ping_ms;
} net_t;

/* The numbers a trend draws, oldest first, newest at the right edge; NaN is a gap. */
typedef struct {
    float      v[SYS_HISTORY_LEN];
    float      v2[SYS_HISTORY_LEN];  /* a second line (upload), when `two` */
    float      hi;                   /* the value at the top; the bottom is 0 */
    lv_color_t color, color2;
    bool       two;
} graph_t;

typedef enum : uint8_t { VIEW_NONE, VIEW_EMPTY, VIEW_LIVE } view_t;

static struct {
    settings_t   *settings;
    lv_obj_t     *root, *blocks, *empty;
    lv_obj_t     *slot[SLOT_COUNT];
    lv_obj_t     *disk_list;
    int32_t       disk_scroll;
    gauge_t       gauge_sig[SLOT_COUNT];
    disks_t       disks_sig;
    net_t         net_sig;
    bool          have_sig[SLOT_COUNT];
    lv_obj_t     *graph[SLOT_COUNT];   /* the trend of a slot, null when it has none; deleted with the slot's contents */
    graph_t       graph_data[SLOT_COUNT];
    sys_series_t  graph_series[SLOT_COUNT], graph_series2[SLOT_COUNT];
    float         graph_hi[SLOT_COUNT];   /* the fixed top, or 0 to follow the data */
    content_t     shown[SLOT_COUNT];      /* what each slot is drawn with now */
    layout_mode_t mode;

    /* edit mode */
    bool          edit;
    int           sel;                    /* the slot being edited */
    lv_obj_t     *hit;                    /* catches the long press; above the blocks while editing, so a tap picks a slot */
    lv_obj_t     *layer;                  /* the outlines and the picker */
    lv_obj_t     *bar_view, *bar_seg[2], *bar_done;   /* in the shell's bar while editing */
    bool          edit_async;             /* a redraw or an exit is queued */
    bool          edit_exit;
    bool          skip_click;
    view_t        view;
    bool          stale, have_stale;
    sys_rec_t     sys;
} sp;

/* ---- small helpers ---- */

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

static lv_obj_t *row_box(lv_obj_t *parent, int gap)
{
    lv_obj_t *o = box(parent, 0, 0, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(o, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(o, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(o, gap, 0);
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

static lv_obj_t *icon(lv_obj_t *parent, icon_t id, int px, lv_color_t color)
{
    lv_obj_t *img = lv_image_create(parent);
    lv_image_set_src(img, px == 24 ? icons_24[id] : icons_20[id]);
    lv_obj_set_style_image_recolor(img, color, 0);
    lv_obj_set_style_image_recolor_opa(img, LV_OPA_COVER, 0);
    return img;
}

/* A label whose text line is centred on `cy`. */
static void centre_line(lv_obj_t *label, const lv_font_t *font, int x, int cy)
{
    lv_obj_set_pos(label, x, cy - lv_font_get_line_height(font) / 2);
}

/* teal on a load, ring or bar; plain on a value; amber and coral as the level says */
static lv_color_t level_color(uint8_t level, lv_color_t normal)
{
    return level == SYS_LEVEL_HOT ? COL_HOT : (level == SYS_LEVEL_WARM ? COL_WARN : normal);
}

/* ---- what each block shows, decided from the sample ---- */

static bool have_pair(opt_f32_t used, opt_f32_t total)
{
    return used.valid && total.valid && total.v > 0.0f && used.v <= total.v;
}

static void fill_temp(gauge_t *g, opt_f32_t temp, bool fahrenheit)
{
    if (temp.valid) {
        g->has_temp = true;
        g->fahrenheit = fahrenheit;
        g->temp = weather_degrees((int16_t)(temp.v * 10.0f), fahrenheit);
        g->temp_level = sysview_temp_level(temp.v);   /* the thresholds are in C whatever unit is shown */
    }
}

static void fill_clock(gauge_t *g, opt_f32_t ghz)
{
    if (ghz.valid) {
        g->has_clock = true;
        g->clock_x10 = (int)(ghz.v * 10.0f + 0.5f);
    }
}

static void fill_bar(gauge_t *g, icon_t ic, const char *label, float pct)
{
    g->has_bar = true;
    g->bar_icon = ic;
    snprintf(g->bar_text, sizeof g->bar_text, "%s", label);
    g->bar_pct = sysview_pct(pct);
}

static gauge_t cpu_gauge(const sys_rec_t *s, bool fahrenheit)
{
    gauge_t g = {};
    g.have = s->cpu_usage.valid;
    if (!g.have) {
        return g;
    }
    g.icon = ICON_CPU;
    g.name = "CPU";
    g.pct = sysview_pct(s->cpu_usage.v);
    g.level = sysview_load_level(s->cpu_usage.v);
    if (s->cpu_power.valid && s->cpu_tdp.valid && s->cpu_tdp.v > 0.0f) {   /* the TDP is the bar's full scale */
        char label[40];
        snprintf(label, sizeof label, "%.0f of %.0f W", (double)s->cpu_power.v, (double)s->cpu_tdp.v);
        fill_bar(&g, ICON_POWER, label, s->cpu_power.v * 100.0f / s->cpu_tdp.v);
    }
    fill_temp(&g, s->cpu_temp, fahrenheit);
    fill_clock(&g, s->cpu_clock);
    return g;
}

static gauge_t gpu_gauge(const sys_rec_t *s, bool fahrenheit)
{
    gauge_t g = {};
    g.have = s->gpu_usage.valid;
    if (!g.have) {
        return g;
    }
    g.icon = ICON_GPU;
    g.name = "GPU";
    g.pct = sysview_pct(s->gpu_usage.v);
    g.level = sysview_load_level(s->gpu_usage.v);
    if (have_pair(s->vram_used, s->vram_total)) {   /* VRAM belongs to the GPU, so it is its bar */
        char used[16], total[16], label[40];
        sysview_fmt_amount(used, sizeof used, s->vram_used.v);
        sysview_fmt_amount(total, sizeof total, s->vram_total.v);
        snprintf(label, sizeof label, "%s of %s GB VRAM", used, total);
        fill_bar(&g, ICON_VRAM, label, s->vram_used.v * 100.0f / s->vram_total.v);
    }
    fill_temp(&g, s->gpu_temp, fahrenheit);
    fill_clock(&g, s->gpu_clock);
    return g;
}

static gauge_t mem_gauge(const sys_rec_t *s)
{
    gauge_t g = {};
    g.have = have_pair(s->ram_used, s->ram_total);
    if (!g.have) {
        return g;
    }
    float pct = s->ram_used.v * 100.0f / s->ram_total.v;
    g.icon = ICON_MEM;
    g.name = "Memory";
    g.pct = sysview_pct(pct);
    g.level = sysview_load_level(pct);
    char used[16], total[16], label[40];
    sysview_fmt_amount(used, sizeof used, s->ram_used.v);
    sysview_fmt_amount(total, sizeof total, s->ram_total.v);
    snprintf(label, sizeof label, "%s of %s GB", used, total);
    fill_bar(&g, ICON_MEM, label, pct);
    g.has_free = true;
    sysview_fmt_amount(g.free_text, sizeof g.free_text, s->ram_total.v - s->ram_used.v);
    return g;
}

static disks_t disks_of(const sys_rec_t *s)
{
    disks_t d = {};
    for (size_t i = 0; i < s->disk_count && i < TELEMETRY_DISKS_MAX; i++) {
        const telemetry_disk_t *src = &s->disks[i];
        snprintf(d.d[i].id, sizeof d.d[i].id, "%s", src->id);
        d.d[i].pct = sysview_pct(src->used_pct);
        d.d[i].level = sysview_disk_level(src->used_pct);
        sysview_fmt_capacity(d.d[i].cap, sizeof d.d[i].cap, src->used_pct, src->total_gb);
        d.count++;
    }
    return d;
}

static net_t net_of(const sys_rec_t *s)
{
    net_t n = {};
    n.have = s->net_rx.valid;
    if (!n.have) {
        return n;
    }
    snprintf(n.name, sizeof n.name, "%s", s->net_name);
    sysview_fmt_rate(n.down, sizeof n.down, s->net_rx.v);
    if (s->net_tx.valid) {
        n.has_up = true;
        sysview_fmt_rate(n.up, sizeof n.up, s->net_tx.v);
    }
    if (s->ping_ms.valid) {   /* a failed ping drops its chip, nothing else moves */
        n.has_ping = true;
        n.ping_ms = (int)(s->ping_ms.v + 0.5f);
    }
    return n;
}

/* ---- trend graph ---- */

/* Copies the last 60 values of a series into a slot's graph, newest at the right. The top is `fixed_hi` when it is
 * above 0, else the largest value with a little air (never under 1, so an idle line does not fill the box).
 * True when the picture changed. */
static bool graph_load(int slot, sys_series_t series, float fixed_hi)
{
    graph_t next = sp.graph_data[slot];
    const sys_history_t *h = &sp.sys.hist;
    float top = 0.0f;
    size_t missing = SYS_HISTORY_LEN - h->count;
    for (size_t j = 0; j < SYS_HISTORY_LEN; j++) {
        float v = NAN, v2 = NAN;
        if (j >= missing && !sys_history_get(h, series, j - missing, &v)) {
            v = NAN;
        }
        if (next.two && j >= missing && !sys_history_get(h, sp.graph_series2[slot], j - missing, &v2)) {
            v2 = NAN;
        }
        next.v[j] = v;
        next.v2[j] = v2;
        if (v == v && v > top) {
            top = v;
        }
        if (v2 == v2 && v2 > top) {
            top = v2;
        }
    }
    next.hi = fixed_hi > 0.0f ? fixed_hi : (top * 1.15f > 1.0f ? top * 1.15f : 1.0f);
    if (memcmp(&next, &sp.graph_data[slot], sizeof next) == 0) {
        return false;
    }
    sp.graph_data[slot] = next;
    return true;
}

/* The mockup's graph: a faint base line, the area under the line at 10 percent, and the line, 3 px with round ends.
 * A missing value breaks the line. */
static void graph_draw(lv_event_t *e)
{
    const graph_t *g = lv_event_get_user_data(e);
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(lv_event_get_target_obj(e), &a);
    int w = (int)lv_area_get_width(&a), h = (int)lv_area_get_height(&a);
    int top = (int)a.y1 + 2, bottom = (int)a.y2 - 2;   /* the 3 px line stays inside the box */

    lv_draw_line_dsc_t base;
    lv_draw_line_dsc_init(&base);
    base.color = COL_LINE;
    base.width = 2;
    base.p1 = (lv_point_precise_t){(lv_value_precise_t)a.x1, (lv_value_precise_t)(a.y2 - 1)};
    base.p2 = (lv_point_precise_t){(lv_value_precise_t)a.x2, (lv_value_precise_t)(a.y2 - 1)};
    lv_draw_line(layer, &base);
    if (h < 8 || g->hi <= 0.0f) {
        return;
    }

    int px[SYS_HISTORY_LEN], py[SYS_HISTORY_LEN];
    for (size_t j = 0; j < SYS_HISTORY_LEN; j++) {
        px[j] = (int)a.x1 + (int)j * (w - 1) / (int)(SYS_HISTORY_LEN - 1);
        float v = g->v[j] != g->v[j] ? 0.0f : (g->v[j] > g->hi ? g->hi : g->v[j]);
        py[j] = bottom - (int)lroundf(v / g->hi * (float)(bottom - top));
    }
    for (size_t j = 0; j + 1 < SYS_HISTORY_LEN; j++) {
        if (g->v[j] != g->v[j] || g->v[j + 1] != g->v[j + 1]) {
            continue;
        }
        for (int x = px[j]; x < px[j + 1]; x++) {   /* 1 px strips: no seams, one opacity */
            int y = py[j] + (py[j + 1] - py[j]) * (x - px[j]) / (px[j + 1] - px[j]);
            lv_draw_rect_dsc_t r;
            lv_draw_rect_dsc_init(&r);
            r.bg_color = g->color;
            r.bg_opa = 26;
            lv_area_t strip = {x, y, x, (int32_t)a.y2 - 2};
            lv_draw_rect(layer, &r, &strip);
        }
    }
    for (int line = 0; line < (g->two ? 2 : 1); line++) {   /* the second line has no area under it */
        const float *v = line == 0 ? g->v : g->v2;
        for (size_t j = 0; j + 1 < SYS_HISTORY_LEN; j++) {
            if (v[j] != v[j] || v[j + 1] != v[j + 1]) {
                continue;
            }
            float a0 = v[j] > g->hi ? g->hi : v[j], a1 = v[j + 1] > g->hi ? g->hi : v[j + 1];
            lv_draw_line_dsc_t d;
            lv_draw_line_dsc_init(&d);
            d.color = line == 0 ? g->color : g->color2;
            d.width = 3;
            d.round_start = d.round_end = true;
            d.p1 = (lv_point_precise_t){(lv_value_precise_t)px[j],
                                        (lv_value_precise_t)(bottom - (int)lroundf(a0 / g->hi * (float)(bottom - top)))};
            d.p2 = (lv_point_precise_t){(lv_value_precise_t)px[j + 1],
                                        (lv_value_precise_t)(bottom - (int)lroundf(a1 / g->hi * (float)(bottom - top)))};
            lv_draw_line(layer, &d);
        }
    }
}

/* A graph object in a block. Its numbers are loaded afterwards, on every refresh. */
static void add_graph(lv_obj_t *blk, int slot, int x, int y, int w, int h, lv_color_t color, sys_series_t series,
                      float fixed_hi)
{
    sp.graph_series[slot] = series;
    sp.graph_hi[slot] = fixed_hi;
    sp.graph_data[slot] = (graph_t){.color = color};
    for (size_t j = 0; j < SYS_HISTORY_LEN; j++) {
        sp.graph_data[slot].v[j] = NAN;
        sp.graph_data[slot].v2[j] = NAN;
    }
    sp.graph[slot] = box(blk, x, y, w, h);
    lv_obj_add_event_cb(sp.graph[slot], graph_draw, LV_EVENT_DRAW_MAIN, &sp.graph_data[slot]);
}

/* ---- drawing ---- */

/* A big number with its unit on the digits' baseline. `x` < 0 centres the pair across the block; `cy` is the middle of
 * the digits. */
static void put_hero(lv_obj_t *blk, const char *digits, const char *unit, const lv_font_t *unit_font, int x, int cy)
{
    lv_obj_t *num = text(blk, FONT_HERO, COL_TEXT, digits);
    lv_obj_set_style_text_letter_space(num, -4, 0);   /* the mockup's -.04em on the 112 px digits */
    lv_obj_t *u = text(blk, unit_font, COL_DIM, unit);
    lv_obj_update_layout(num);
    lv_obj_update_layout(u);
    constexpr int GAP = 4;
    if (x < 0) {
        x = BLOCK_W / 2 - (lv_obj_get_width(num) + GAP + lv_obj_get_width(u)) / 2;
    }
    int ascent = FONT_HERO->line_height - FONT_HERO->base_line;
    int top = cy + FONT_HERO->cap_height / 2 - ascent;
    lv_obj_set_pos(num, x, top);
    int baseline = top + ascent;
    lv_obj_set_pos(u, x + lv_obj_get_width(num) + GAP, baseline - (unit_font->line_height - unit_font->base_line));
}

static void build_ring(lv_obj_t *blk, const gauge_t *g)
{
    lv_obj_t *arc = lv_arc_create(blk);
    lv_obj_remove_style(arc, nullptr, LV_PART_KNOB);
    lv_obj_set_clickable(arc, false);
    lv_obj_set_size(arc, RING_SIZE, RING_SIZE);
    lv_obj_set_pos(arc, (BLOCK_W - RING_SIZE) / 2, RING_CY - RING_SIZE / 2);
    lv_arc_set_rotation(arc, 135);
    lv_arc_set_bg_angles(arc, 0, 270);
    lv_arc_set_range(arc, 0, 100);
    lv_arc_set_value(arc, g->pct);
    lv_obj_set_style_bg_opa(arc, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(arc, 0, 0);
    lv_obj_set_style_pad_all(arc, 0, 0);
    lv_obj_set_style_arc_width(arc, RING_WIDTH, LV_PART_MAIN);
    lv_obj_set_style_arc_color(arc, COL_LINE, LV_PART_MAIN);
    lv_obj_set_style_arc_rounded(arc, true, LV_PART_MAIN);
    lv_obj_set_style_arc_width(arc, RING_WIDTH, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(arc, level_color(g->level, COL_COOL), LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(arc, true, LV_PART_INDICATOR);

    /* the number and its percent sign, centred as one group on the ring, the sign on the digits' baseline */
    char digits[8];
    snprintf(digits, sizeof digits, "%d", g->pct);
    put_hero(blk, digits, "%", FONT_TEXT, -1, RING_CY);   /* the digits sit centred on the ring */
}

static void build_bar(lv_obj_t *blk, const gauge_t *g)
{
    lv_obj_t *label = row_box(blk, 8);
    icon(label, g->bar_icon, 20, COL_DIM);
    text(label, FONT_LABEL, COL_DIM, g->bar_text);
    lv_obj_update_layout(label);
    lv_obj_set_pos(label, 0, BAR_LABEL_CY - lv_obj_get_height(label) / 2);

    lv_obj_t *track = box(blk, 0, BAR_Y, BLOCK_W, BAR_H);
    lv_obj_set_style_bg_color(track, COL_LINE, 0);
    lv_obj_set_style_bg_opa(track, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(track, BAR_H / 2, 0);
    if (g->bar_pct > 0) {
        lv_obj_t *fill = box(track, 0, 0, BLOCK_W * g->bar_pct / 100 > BAR_H ? BLOCK_W * g->bar_pct / 100 : BAR_H, BAR_H);
        lv_obj_set_style_bg_color(fill, level_color(sysview_load_level((float)g->bar_pct), COL_COOL), 0);
        lv_obj_set_style_bg_opa(fill, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(fill, BAR_H / 2, 0);
    }
}

static void build_chips(lv_obj_t *blk, const gauge_t *g, int y)
{
    lv_obj_t *row = row_box(blk, 22);
    lv_obj_set_height(row, CHIPS_H);
    lv_obj_set_pos(row, 0, y);
    char s[24];
    if (g->has_temp) {
        lv_color_t c = level_color(g->temp_level, COL_TEXT);
        lv_obj_t *item = row_box(row, 6);
        icon(item, ICON_TEMP, 24, c);
        snprintf(s, sizeof s, "%d\xC2\xB0%c", g->temp, g->fahrenheit ? 'F' : 'C');
        text(item, FONT_TEXT, c, s);
    }
    if (g->has_clock) {
        lv_obj_t *item = row_box(row, 6);
        icon(item, ICON_SPEED, 24, COL_TEXT);
        snprintf(s, sizeof s, "%d.%d", g->clock_x10 / 10, g->clock_x10 % 10);
        text(item, FONT_TEXT, COL_TEXT, s);
        text(item, FONT_LABEL, COL_DIM, "GHz");
    }
    if (g->has_free) {
        lv_obj_t *item = row_box(row, 6);
        icon(item, ICON_MEM, 24, COL_TEXT);
        text(item, FONT_TEXT, COL_TEXT, g->free_text);
        text(item, FONT_LABEL, COL_DIM, "GB free");
    }
}

/* The icon and name at the top of a block; returns the name so a block can add a line beside it. */
static lv_obj_t *build_head(lv_obj_t *blk, icon_t ic, const char *name)
{
    icon(blk, ic, 24, COL_DIM);
    lv_obj_set_pos(lv_obj_get_child(blk, -1), 0, (HEAD_H - 24) / 2);
    lv_obj_t *l = text(blk, FONT_TEXT, COL_DIM, name);
    centre_line(l, FONT_TEXT, 32, HEAD_H / 2);
    return l;
}

static void build_gauge(lv_obj_t *blk, int slot, const gauge_t *g)
{
    lv_obj_clean(blk);
    sp.graph[slot] = nullptr;
    if (!g->have) {   /* the slot stays empty and keeps its place */
        return;
    }
    build_head(blk, g->icon, g->name);
    build_ring(blk, g);
    if (g->has_bar) {
        build_bar(blk, g);
    }
    if (g->has_temp || g->has_clock || g->has_free) {
        build_chips(blk, g, CHIPS_Y);
    }
}

/* Trends view: the load and its chips on the left, the last 60 seconds on the right. The bar's line (power, VRAM)
 * sits beside the name. */
static void build_trend(lv_obj_t *blk, int slot, const gauge_t *g)
{
    lv_obj_clean(blk);
    sp.graph[slot] = nullptr;
    if (!g->have) {
        return;
    }
    lv_obj_t *name = build_head(blk, g->icon, g->name);
    if (g->has_bar) {
        lv_obj_update_layout(name);
        lv_obj_t *sec = text(blk, FONT_LABEL, COL_DIM, g->bar_text);
        centre_line(sec, FONT_LABEL, 32 + lv_obj_get_width(name) + 14, HEAD_H / 2);
    }
    char digits[8];
    snprintf(digits, sizeof digits, "%d", g->pct);
    put_hero(blk, digits, "%", FONT_TEXT, 0, TREND_HERO_CY);
    if (g->has_temp || g->has_clock) {
        build_chips(blk, g, TREND_H - CHIPS_H);
    }
    add_graph(blk, slot, TREND_GRAPH_X, GRAPH_Y, TREND_W - TREND_GRAPH_X, TREND_H - GRAPH_Y,
              level_color(g->level, COL_COOL), slot == SLOT_CPU ? SYS_SERIES_CPU : SYS_SERIES_GPU, 100.0f);
}

/* The number look of a CPU, GPU or Memory block (Columns): the load as a big number, its trend, then the same bar
 * and chips as the ring. */
static void build_number(lv_obj_t *blk, int slot, const gauge_t *g, sys_series_t series)
{
    lv_obj_clean(blk);
    sp.graph[slot] = nullptr;
    if (!g->have) {
        return;
    }
    build_head(blk, g->icon, g->name);
    char digits[8];
    snprintf(digits, sizeof digits, "%d", g->pct);
    put_hero(blk, digits, "%", FONT_TEXT, 0, NET_HERO_CY);
    int bottom = g->has_bar ? BAR_LABEL_CY - 24 : CHIPS_Y - 16;
    add_graph(blk, slot, 0, NET_GRAPH_Y, BLOCK_W, bottom - NET_GRAPH_Y, level_color(g->level, COL_COOL), series, 100.0f);
    if (g->has_bar) {
        build_bar(blk, g);
    }
    if (g->has_temp || g->has_clock || g->has_free) {
        build_chips(blk, g, CHIPS_Y);
    }
}

/* ---- Network ---- */

typedef enum : uint8_t { NET_TREND, NET_NUMBERS, NET_LINES } net_look_t;

/* "Network" and the adapter's name, dim, as far as it fits. */
static void net_head(lv_obj_t *blk, const net_t *n)
{
    lv_obj_t *name = build_head(blk, ICON_NET, "Network");
    if (n->name[0] != '\0') {
        lv_obj_update_layout(name);
        int x = 32 + lv_obj_get_width(name) + 14;
        lv_obj_t *adapter = text(blk, FONT_LABEL, COL_DIM, n->name);
        lv_label_set_long_mode(adapter, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_width(adapter, BLOCK_W - x);
        centre_line(adapter, FONT_LABEL, x, HEAD_H / 2);
    }
}

/* One chip: an icon, a value and a unit. */
static void net_chip(lv_obj_t *row, icon_t ic, const char *value, const char *unit)
{
    lv_obj_t *item = row_box(row, 6);
    icon(item, ic, 24, COL_TEXT);
    text(item, FONT_TEXT, COL_TEXT, value);
    text(item, FONT_LABEL, COL_DIM, unit);
}

/* The chips row at the bottom: upload (not on the looks that already show it) and ping. */
static void net_chips(lv_obj_t *blk, const net_t *n, bool with_up)
{
    bool up = with_up && n->has_up;
    if (!up && !n->has_ping) {
        return;
    }
    lv_obj_t *row = row_box(blk, 22);
    lv_obj_set_height(row, CHIPS_H);
    lv_obj_set_pos(row, 0, CHIPS_Y);
    if (up) {
        net_chip(row, ICON_UPL, n->up, "MB/s");
    }
    if (n->has_ping) {
        char s[16];
        snprintf(s, sizeof s, "%d", n->ping_ms);
        net_chip(row, ICON_PING, s, "ms");
    }
}

/* A big rate with its arrow: download in teal, upload plain. */
static void net_big(lv_obj_t *blk, icon_t ic, lv_color_t color, const char *value, int cy)
{
    icon(blk, ic, 24, color);
    lv_obj_set_pos(lv_obj_get_child(blk, -1), 0, cy - 12);
    put_hero(blk, value, "MB/s", FONT_LABEL, 26, cy);
}

/* A network has no capacity, so none of the three looks has a bar. Trend: download as the big number, its trend, then
 * upload and ping. Numbers: download and upload as big numbers, ping under. Two lines: both rates in a row over one
 * graph with a line each, ping under. */
static void build_net(lv_obj_t *blk, int slot, const net_t *n, net_look_t look)
{
    lv_obj_clean(blk);
    sp.graph[slot] = nullptr;
    if (!n->have) {
        return;
    }
    net_head(blk, n);
    if (look == NET_NUMBERS) {
        net_big(blk, ICON_DOWN, COL_COOL, n->down, 100);
        if (n->has_up) {
            net_big(blk, ICON_UPL, COL_TEXT, n->up, 240);
        }
        net_chips(blk, n, false);
    } else if (look == NET_LINES) {
        lv_obj_t *row = row_box(blk, 8);
        lv_obj_set_pos(row, 0, 44);
        icon(row, ICON_DOWN, 24, COL_COOL);
        text(row, FONT_VALUE, COL_TEXT, n->down);
        if (n->has_up) {
            lv_obj_t *gap = icon(row, ICON_UPL, 24, COL_TEXT);
            lv_obj_set_style_margin_left(gap, 12, 0);
            text(row, FONT_VALUE, COL_TEXT, n->up);
        }
        text(row, FONT_LABEL, COL_DIM, "MB/s");
        constexpr int Y = 96;
        add_graph(blk, slot, 0, Y, BLOCK_W, CHIPS_Y - 16 - Y, COL_COOL, SYS_SERIES_DOWN, 0.0f);
        if (n->has_up) {
            sp.graph_series2[slot] = SYS_SERIES_UP;
            sp.graph_data[slot].two = true;
            sp.graph_data[slot].color2 = COL_TEXT;
        }
        net_chips(blk, n, false);
    } else {
        net_big(blk, ICON_DOWN, COL_COOL, n->down, NET_HERO_CY);
        add_graph(blk, slot, 0, NET_GRAPH_Y, BLOCK_W, NET_GRAPH_H, COL_COOL, SYS_SERIES_DOWN, 0.0f);
        net_chips(blk, n, true);
    }
}

static void build_disks(lv_obj_t *blk, const disks_t *d)
{
    if (sp.disk_list) {   /* keep the place the list was scrolled to */
        sp.disk_scroll = lv_obj_get_scroll_y(sp.disk_list);
    }
    sp.disk_list = nullptr;
    lv_obj_clean(blk);
    if (d->count == 0) {
        return;
    }
    icon(blk, ICON_DISK, 24, COL_DIM);
    lv_obj_set_pos(lv_obj_get_child(blk, -1), 0, (HEAD_H - 24) / 2);
    centre_line(text(blk, FONT_TEXT, COL_DIM, "Disks"), FONT_TEXT, 32, HEAD_H / 2);

    lv_obj_t *list = box(blk, 0, HEAD_H, BLOCK_W, DISK_ROW_H * DISK_SHOWN);
    lv_obj_set_scrollable(list, d->count > DISK_SHOWN);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);
    lv_obj_set_scroll_snap_y(list, LV_SCROLL_SNAP_START);
    lv_obj_set_scroll_elastic(list, false);
    lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_width(list, 4, LV_PART_SCROLLBAR);
    lv_obj_set_style_radius(list, 2, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_color(list, COL_DIM, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(list, LV_OPA_COVER, LV_PART_SCROLLBAR);
    sp.disk_list = list;

    for (int i = 0; i < d->count; i++) {
        lv_obj_t *row = box(list, 0, i * DISK_ROW_H, BLOCK_W, DISK_ROW_H);
        lv_obj_set_snappable(row, true);
        constexpr int LINE_Y = 16;
        constexpr int LINE_H = 32;
        lv_obj_t *id = text(row, FONT_DATE, COL_TEXT, d->d[i].id);
        centre_line(id, FONT_DATE, 0, LINE_Y + LINE_H / 2);

        char n[8];
        snprintf(n, sizeof n, "%d", d->d[i].pct);
        lv_color_t c = level_color(d->d[i].level, COL_TEXT);   /* only a nearly full drive is coloured */
        lv_obj_t *pct = row_box(row, 4);
        text(pct, FONT_VALUE, c, n);
        text(pct, FONT_LABEL, COL_DIM, "%");
        lv_obj_update_layout(pct);
        lv_obj_set_pos(pct, BLOCK_W - 14 - lv_obj_get_width(pct), LINE_Y + (LINE_H - lv_obj_get_height(pct)) / 2);

        lv_obj_t *track = box(row, 0, LINE_Y + LINE_H + 4, BLOCK_W - 14, BAR_H);
        lv_obj_set_style_bg_color(track, COL_LINE, 0);
        lv_obj_set_style_bg_opa(track, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(track, BAR_H / 2, 0);
        int w = (BLOCK_W - 14) * d->d[i].pct / 100;
        if (d->d[i].pct > 0) {
            lv_obj_t *fill = box(track, 0, 0, w > BAR_H ? w : BAR_H, BAR_H);
            lv_obj_set_style_bg_color(fill, level_color(d->d[i].level, COL_COOL), 0);
            lv_obj_set_style_bg_opa(fill, LV_OPA_COVER, 0);
            lv_obj_set_style_radius(fill, BAR_H / 2, 0);
        }
        lv_obj_t *cap = text(row, FONT_LABEL, COL_DIM, d->d[i].cap);
        lv_obj_set_pos(cap, 0, LINE_Y + LINE_H + 4 + BAR_H + 4);
    }
    lv_obj_update_layout(list);
    int32_t max = (d->count > DISK_SHOWN ? d->count - DISK_SHOWN : 0) * DISK_ROW_H;
    lv_obj_scroll_to_y(list, sp.disk_scroll < max ? sp.disk_scroll : max, LV_ANIM_OFF);
}

static void build_empty(void)
{
    lv_obj_clean(sp.empty);
    lv_obj_set_flex_flow(sp.empty, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(sp.empty, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(sp.empty, 14, 0);
    lv_obj_t *img = lv_image_create(sp.empty);
    lv_image_set_src(img, &icon_pc_64);
    lv_obj_set_style_image_recolor(img, COL_FAINT, 0);
    lv_obj_set_style_image_recolor_opa(img, LV_OPA_COVER, 0);
    text(sp.empty, FONT_DATE, COL_TEXT, "PC not connected");
    text(sp.empty, FONT_TEXT, COL_DIM, "Waiting for the PC app");
}

/* ---- what a slot may show ---- */

static const char *const COLS_KEY[4] = {"sys.c0", "sys.c1", "sys.c2", "sys.c3"};
static const char *const TREND_KEY[2] = {"sys.t2", "sys.t3"};

static layout_mode_t mode_of(const settings_t *s)
{
    return s->v.sys_view == 1 ? MODE_TRENDS : MODE_COLUMNS;
}

static bool trends_now(void)
{
    return mode_of(sp.settings) == MODE_TRENDS;
}

/* Columns: all four slots can be changed. Trends: CPU and GPU on the left are fixed, the two right slots can. */
static bool slot_editable(bool trends, int slot)
{
    return !trends || slot >= SLOT_MEM;
}

/* Columns: the first three show CPU, GPU or Memory, the fourth Disks or Network. Trends, right slots: Memory, Disks or
 * Network. A content shows once on a page, so choosing one that is already shown swaps the two slots. */
static bool slot_allows(bool trends, int slot, content_t c)
{
    subject_t s = SUBJECT[c];
    if (trends) {
        return slot >= SLOT_MEM && s >= SUBJ_MEM;
    }
    return slot < SLOT_FOURTH ? s <= SUBJ_MEM : s >= SUBJ_DISKS;
}

/* The slot number is also its default content: CPU, GPU, Memory, Disks. */
static content_t content_of(bool trends, int slot)
{
    if (trends && slot < SLOT_MEM) {
        return (content_t)slot;
    }
    int32_t v = trends ? sp.settings->v.sys_trend[slot - SLOT_MEM] : sp.settings->v.sys_cols[slot];
    return v >= 0 && v < C_COUNT && slot_allows(trends, slot, (content_t)v) ? (content_t)v : (content_t)slot;
}

static const char *slot_key(bool trends, int slot)
{
    return trends ? TREND_KEY[slot - SLOT_MEM] : COLS_KEY[slot];
}

static int slot_x(int slot)
{
    return LAYOUT_MARGIN + slot * BLOCK_STEP;
}

/* ---- edit mode ---- */

static void edit_enter(void);
static void edit_leave(void);
static void edit_render(void);

static void edit_async_cb(void *unused)
{
    (void)unused;
    sp.edit_async = false;
    if (!sp.edit) {
        return;
    }
    if (sp.edit_exit) {
        edit_leave();
    } else {
        edit_render();
    }
}

/* Deleting the control that is handling a tap is not safe, so a tap asks and the change comes right after. */
static void edit_request(bool leave)
{
    sp.edit_exit = sp.edit_exit || leave;
    if (!sp.edit_async) {
        sp.edit_async = true;
        lv_async_call(edit_async_cb, nullptr);
    }
}

static void pick_event(lv_event_t *e)
{
    content_t c = (content_t)(uintptr_t)lv_event_get_user_data(e);
    bool trends = trends_now();
    content_t old = content_of(trends, sp.sel);
    if (c != old) {
        for (int j = 0; j < SLOT_COUNT; j++) {   /* the slot that had it gets what this one had */
            if (j != sp.sel && slot_editable(trends, j) && SUBJECT[content_of(trends, j)] == SUBJECT[c] &&
                slot_allows(trends, j, old)) {
                settings_set(sp.settings, slot_key(trends, j), old, lv_tick_get());
            }
        }
        settings_set(sp.settings, slot_key(trends, sp.sel), c, lv_tick_get());
    }
    edit_request(false);
}

static void view_event(lv_event_t *e)
{
    settings_set(sp.settings, "sys.view", (int32_t)(uintptr_t)lv_event_get_user_data(e), lv_tick_get());
    edit_request(false);
}

static void done_event(lv_event_t *e)
{
    (void)e;
    edit_request(true);
}

/* A tap on a slot's outline selects it. */
static void hit_event(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED) {
        sp.skip_click = false;
    } else if (code == LV_EVENT_LONG_PRESSED && !sp.edit) {
        edit_enter();
        sp.skip_click = true;   /* letting go of the long press is not a tap on a slot */
    } else if (code == LV_EVENT_CLICKED && sp.edit && !sp.skip_click) {
        lv_point_t p;
        lv_indev_get_point(lv_indev_active(), &p);
        bool trends = trends_now();
        for (int i = 0; i < SLOT_COUNT; i++) {
            lv_area_t a;
            lv_obj_get_coords(sp.slot[i], &a);
            if (slot_editable(trends, i) && !lv_obj_is_hidden(sp.slot[i]) &&
                p.x >= a.x1 - OUTLINE_PAD_X && p.x < a.x1 - OUTLINE_PAD_X + OUTLINE_W) {
                sp.sel = i;
                edit_request(false);
                return;
            }
        }
    }
}

/* A small ring, the picker's picture of a ring look. */
static void mini_ring(lv_obj_t *parent, int pct, lv_color_t color)
{
    constexpr int D = 34;
    lv_obj_t *arc = lv_arc_create(parent);
    lv_obj_remove_style(arc, nullptr, LV_PART_KNOB);
    lv_obj_set_clickable(arc, false);
    lv_obj_set_size(arc, D, D);
    lv_arc_set_rotation(arc, 135);
    lv_arc_set_bg_angles(arc, 0, 270);
    lv_arc_set_range(arc, 0, 100);
    lv_arc_set_value(arc, pct);
    lv_obj_set_style_bg_opa(arc, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(arc, 0, 0);
    lv_obj_set_style_pad_all(arc, 0, 0);
    lv_obj_set_style_arc_width(arc, 5, LV_PART_MAIN);
    lv_obj_set_style_arc_color(arc, COL_LINE, LV_PART_MAIN);
    lv_obj_set_style_arc_width(arc, 5, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(arc, color, LV_PART_INDICATOR);
}

/* A live value to show on a picker tile, so the choice is recognised at a glance: a small ring for a ring look, the
 * number alone for a number look. */
static void build_preview(lv_obj_t *tile, content_t c)
{
    static const icon_t ICONS[] = {[SUBJ_CPU] = ICON_CPU, [SUBJ_GPU] = ICON_GPU, [SUBJ_MEM] = ICON_MEM,
                                   [SUBJ_DISKS] = ICON_DISK, [SUBJ_NET] = ICON_DOWN};
    subject_t subject = SUBJECT[c];
    char s[24] = "";
    const char *unit = "";
    int pct = -1;
    const sys_rec_t *r = &sp.sys;
    switch (subject) {
    case SUBJ_CPU:
        pct = r->cpu_usage.valid ? sysview_pct(r->cpu_usage.v) : -1;
        break;
    case SUBJ_GPU:
        pct = r->gpu_usage.valid ? sysview_pct(r->gpu_usage.v) : -1;
        break;
    case SUBJ_MEM:
        pct = have_pair(r->ram_used, r->ram_total) ? sysview_pct(r->ram_used.v * 100.0f / r->ram_total.v) : -1;
        break;
    case SUBJ_DISKS:
        if (r->disk_count > 0) {
            snprintf(s, sizeof s, "%u", (unsigned)r->disk_count);
            unit = r->disk_count == 1 ? "drive" : "drives";
        }
        break;
    case SUBJ_NET:
        if (r->net_rx.valid) {
            sysview_fmt_rate(s, sizeof s, r->net_rx.v);
            unit = "MB/s";
        }
        break;
    }
    if (pct >= 0) {
        snprintf(s, sizeof s, "%d", pct);
        unit = "%";
    }
    bool ring = c == C_CPU || c == C_GPU || c == C_MEM;
    bool number = c == C_CPU_NUM || c == C_GPU_NUM || c == C_MEM_NUM;
    lv_obj_t *row = row_box(tile, 8);
    if (ring && pct >= 0) {
        mini_ring(row, pct, level_color(sysview_load_level((float)pct), COL_COOL));
    } else if (!number) {
        icon(row, ICONS[subject], 24, COL_DIM);
    }
    if (s[0] != '\0') {
        text(row, FONT_VALUE, COL_TEXT, s);
        text(row, FONT_LABEL, COL_DIM, unit);
    }
    lv_obj_set_pos(row, 14, 12);
}

/* The picker covers half of the page, so the slots on that half cannot be tapped. This moves the selection across. */
static void other_event(lv_event_t *e)
{
    (void)e;
    sp.sel = sp.sel < SLOT_MEM ? SLOT_MEM : SLOT_CPU;
    edit_request(false);
}

static void build_other_button(int x, bool picker_right)
{
    constexpr int H = 52;
    lv_obj_t *b = box(sp.layer, x, BLOCK_Y + BLOCK_H - H, PICK_W, H);
    lv_obj_set_style_border_width(b, 1, 0);
    lv_obj_set_style_border_color(b, COL_COOL, 0);
    lv_obj_set_style_border_opa(b, LV_OPA_60, 0);
    lv_obj_set_style_radius(b, 10, 0);
    lv_obj_set_clickable(b, true);
    lv_obj_add_event_cb(b, other_event, LV_EVENT_CLICKED, nullptr);
    lv_obj_t *row = row_box(b, 10);
    text(row, FONT_TEXT, COL_COOL, picker_right ? "Edit columns 3 and 4" : "Edit columns 1 and 2");
    icon(row, ICON_CHEV, 24, COL_COOL);
    lv_obj_update_layout(row);
    lv_obj_center(row);
}

static void build_picker(int x)
{
    static const char *const NAMES[C_COUNT] = {
        [C_CPU] = "CPU ring",       [C_CPU_NUM] = "CPU number",       [C_GPU] = "GPU ring",
        [C_GPU_NUM] = "GPU number", [C_MEM] = "Memory ring",          [C_MEM_NUM] = "Memory number",
        [C_DISKS] = "Disks",        [C_NET] = "Net trend",            [C_NET_NUM] = "Net numbers",
        [C_NET_LINES] = "Net two lines",
    };
    static const content_t ORDER[C_COUNT] = {C_CPU, C_CPU_NUM, C_GPU, C_GPU_NUM, C_MEM, C_MEM_NUM,
                                             C_DISKS, C_NET, C_NET_NUM, C_NET_LINES};
    bool trends = trends_now();
    constexpr int TILE_W = (PICK_W - 2 * PICK_GAP) / 3;
    int n = 0;
    for (int ci = 0; ci < C_COUNT; ci++) {
        content_t c = ORDER[ci];
        if (!slot_allows(trends, sp.sel, c)) {
            continue;
        }
        bool cur = c == content_of(trends, sp.sel);
        lv_obj_t *t = box(sp.layer, x + (n % 3) * (TILE_W + PICK_GAP), BLOCK_Y + (n / 3) * (PICK_TILE_H + PICK_GAP),
                          TILE_W, PICK_TILE_H);
        n++;
        lv_obj_set_style_border_width(t, cur ? 2 : 1, 0);
        lv_obj_set_style_border_color(t, cur ? COL_COOL : COL_TEXT, 0);
        lv_obj_set_style_border_opa(t, cur ? LV_OPA_COVER : LV_OPA_30, 0);
        lv_obj_set_style_radius(t, 10, 0);
        if (cur) {
            lv_obj_set_style_bg_color(t, COL_COOL, 0);
            lv_obj_set_style_bg_opa(t, LV_OPA_10, 0);
        }
        lv_obj_set_clickable(t, true);
        lv_obj_add_event_cb(t, pick_event, LV_EVENT_CLICKED, (void *)(uintptr_t)c);
        build_preview(t, c);
        lv_obj_t *name = text(t, FONT_LABEL, cur ? COL_COOL : COL_DIM, NAMES[c]);
        lv_obj_set_pos(name, 14, PICK_TILE_H - 20 - 12 - 4);
    }
}


/* Outlines on the slots that can be changed, the picker on the other half of the page. */
static void edit_render(void)
{
    bool trends = trends_now();
    if (!slot_editable(trends, sp.sel)) {
        sp.sel = trends ? SLOT_MEM : SLOT_CPU;
    }
    bool picker_right = !trends && sp.sel < SLOT_MEM;
    lv_obj_clean(sp.layer);
    for (int i = 0; i < SLOT_COUNT; i++) {
        bool hidden = picker_right ? i >= SLOT_MEM : i < SLOT_MEM;
        lv_obj_set_hidden(sp.slot[i], hidden);
        if (hidden || !slot_editable(trends, i)) {
            continue;
        }
        bool sel = i == sp.sel;
        lv_obj_t *o = box(sp.layer, slot_x(i) - OUTLINE_PAD_X, OUTLINE_Y, OUTLINE_W, BLOCK_H + 8);
        lv_obj_set_style_radius(o, 4, 0);
        lv_obj_set_style_border_width(o, sel ? 2 : 1, 0);
        lv_obj_set_style_border_color(o, sel ? COL_COOL : COL_TEXT, 0);
        lv_obj_set_style_border_opa(o, sel ? LV_OPA_COVER : LV_OPA_40, 0);
        if (sel) {
            lv_obj_set_style_bg_color(o, COL_COOL, 0);
            lv_obj_set_style_bg_opa(o, LV_OPA_10, 0);
        }
    }
    int picker_x = picker_right ? slot_x(SLOT_MEM) : LAYOUT_MARGIN;
    build_picker(picker_x);
    if (!trends) {   /* Trends has no other side to reach: the left is fixed */
        build_other_button(picker_x, picker_right);
    }
    for (int v = 0; v < 2; v++) {   /* the View switch shows the page's current view */
        bool on = v == (trends ? 1 : 0);
        lv_obj_set_style_bg_color(sp.bar_seg[v], COL_COOL, 0);
        lv_obj_set_style_bg_opa(sp.bar_seg[v], on ? LV_OPA_20 : LV_OPA_TRANSP, 0);
        lv_obj_set_style_text_color(lv_obj_get_child(sp.bar_seg[v], 0), on ? COL_TEXT : COL_DIM, 0);
    }
}

/* Long press: the View switch replaces the page dots and Done replaces the sun and the gear (docs/mockups/system.html). */
static void edit_enter(void)
{
    if (sp.edit || sp.view != VIEW_LIVE) {
        return;
    }
    sp.edit = true;
    sp.edit_exit = false;
    sp.sel = trends_now() ? SLOT_MEM : SLOT_CPU;
    lv_obj_t *bar = shell_bar_takeover(true);

    sp.bar_view = row_box(bar, 8);
    lv_obj_set_pos(sp.bar_view, LAYOUT_MARGIN, (LAYOUT_BAR_H - 34) / 2);
    lv_obj_set_height(sp.bar_view, 34);
    lv_obj_set_style_pad_column(sp.bar_view, 4, 0);
    lv_obj_t *l = text(sp.bar_view, FONT_LABEL, COL_DIM, "View");
    lv_obj_set_style_pad_right(l, 10, 0);
    static const char *const VIEWS[2] = {"Columns", "Trends"};
    for (int v = 0; v < 2; v++) {
        lv_obj_t *seg = row_box(sp.bar_view, 0);
        lv_obj_set_height(seg, 34);
        lv_obj_set_style_pad_hor(seg, 14, 0);
        lv_obj_set_style_radius(seg, 8, 0);
        lv_obj_set_clickable(seg, true);
        lv_obj_add_event_cb(seg, view_event, LV_EVENT_CLICKED, (void *)(uintptr_t)v);
        text(seg, FONT_TEXT, COL_DIM, VIEWS[v]);
        sp.bar_seg[v] = seg;
    }

    sp.bar_done = row_box(bar, 8);
    lv_obj_set_height(sp.bar_done, LAYOUT_BAR_H);
    lv_obj_set_style_pad_hor(sp.bar_done, 12, 0);
    lv_obj_set_clickable(sp.bar_done, true);
    lv_obj_add_event_cb(sp.bar_done, done_event, LV_EVENT_CLICKED, nullptr);
    icon(sp.bar_done, ICON_CHECK, 24, COL_OK);
    text(sp.bar_done, FONT_TEXT, COL_OK, "Done");
    lv_obj_update_layout(sp.bar_done);
    lv_obj_set_pos(sp.bar_done, LAYOUT_SCREEN_W - LAYOUT_MARGIN + 12 - lv_obj_get_width(sp.bar_done), 0);

    lv_obj_move_foreground(sp.hit);   /* now a tap picks a slot, and the disk list does not scroll */
    sp.layer = box(sp.root, 0, 0, LAYOUT_SCREEN_W, LAYOUT_AREA_H);
    edit_render();
}

static void edit_leave(void)
{
    if (!sp.edit) {
        return;
    }
    sp.edit = false;
    sp.edit_exit = false;
    lv_obj_delete(sp.layer);
    lv_obj_delete(sp.bar_view);
    lv_obj_delete(sp.bar_done);
    sp.layer = sp.bar_view = sp.bar_done = nullptr;
    sp.bar_seg[0] = sp.bar_seg[1] = nullptr;
    shell_bar_takeover(false);
    for (int i = 0; i < SLOT_COUNT; i++) {
        lv_obj_set_hidden(sp.slot[i], false);
    }
    lv_obj_move_background(sp.hit);
}

/* ---- the page ---- */

/* The mockup's night background (linear-gradient(160deg, #0D1020, #151934 58%, #1E1B3D)), drawn straight down like the
 * other pages: a diagonal needs LVGL's complex gradients, which cost CPU on every redraw of the screen. */
static void tint(lv_obj_t *tile)
{
    static lv_grad_dsc_t grad;
    static const lv_color_t stops[3] = {LV_COLOR_MAKE(0x0D, 0x10, 0x20), LV_COLOR_MAKE(0x15, 0x19, 0x34),
                                        LV_COLOR_MAKE(0x1E, 0x1B, 0x3D)};
    static const lv_opa_t opas[3] = {LV_OPA_COVER, LV_OPA_COVER, LV_OPA_COVER};
    static const uint8_t fracs[3] = {0, 148, 255};
    lv_grad_init_stops(&grad, stops, opas, fracs, 3);
    lv_grad_vertical_init(&grad);
    lv_obj_set_style_bg_grad(tile, &grad, 0);
    lv_obj_set_style_bg_opa(tile, LV_OPA_COVER, 0);
}

void system_page_build(lv_obj_t *tile, settings_t *settings)
{
    memset(&sp, 0, sizeof sp);
    sp.settings = settings;
    tint(tile);
    lv_obj_set_scrollable(tile, false);
    lv_obj_set_style_pad_all(tile, 0, 0);
    sp.root = box(tile, 0, LAYOUT_BAR_H, LAYOUT_SCREEN_W, LAYOUT_AREA_H);
    sp.hit = box(sp.root, 0, 0, LAYOUT_SCREEN_W, LAYOUT_AREA_H);   /* under the blocks: a long press anywhere starts editing */
    lv_obj_set_clickable(sp.hit, true);
    lv_obj_add_event_cb(sp.hit, hit_event, LV_EVENT_ALL, nullptr);
    sp.blocks = box(sp.root, 0, 0, LAYOUT_SCREEN_W, LAYOUT_AREA_H);
    for (int i = 0; i < SLOT_COUNT; i++) {
        sp.slot[i] = box(sp.blocks, 0, 0, BLOCK_W, BLOCK_H);
        sp.shown[i] = C_NONE;
    }
    sp.mode = MODE_NONE;   /* the first refresh places the slots */
    sp.empty = box(sp.root, 0, 0, LAYOUT_SCREEN_W, LAYOUT_AREA_H);
    lv_obj_set_hidden(sp.blocks, true);
    lv_obj_set_hidden(sp.empty, true);
}

static void place_slot(int i, int x, int y, int w, int h)
{
    lv_obj_set_pos(sp.slot[i], x, y);
    lv_obj_set_size(sp.slot[i], w, h);
}

/* Moves the four slots for a layout and empties them, so the next refresh draws every block again. The
 * Trends view puts CPU and GPU on the left in two wide blocks; the two right slots keep the Columns positions. */
static void apply_mode(layout_mode_t mode)
{
    sp.mode = mode;
    sp.disk_list = nullptr;
    sp.disk_scroll = 0;
    for (int i = 0; i < SLOT_COUNT; i++) {
        lv_obj_clean(sp.slot[i]);
        sp.graph[i] = nullptr;
        sp.have_sig[i] = false;
        sp.shown[i] = C_NONE;
        place_slot(i, slot_x(i), BLOCK_Y, BLOCK_W, BLOCK_H);
    }
    if (mode == MODE_TRENDS) {
        place_slot(SLOT_CPU, LAYOUT_MARGIN, BLOCK_Y, TREND_W, TREND_H);
        place_slot(SLOT_GPU, LAYOUT_MARGIN, BLOCK_Y + BLOCK_H - TREND_H, TREND_W, TREND_H);
    }
}

void system_page_refresh(const store_t *store, uint32_t now_ms)
{
    if (sp.root == nullptr) {
        return;
    }
    store_info_t info = {};
    bool have = store_read(store, STORE_SYS, &sp.sys, sizeof sp.sys, now_ms, &info);
    bool linked = have && info.src != SRC_NONE && info.freshness != REC_OFFLINE;

    if (!linked) {   /* the PC is off, asleep or the app is not running: one message, nothing else */
        edit_leave();
        if (sp.view != VIEW_EMPTY) {
            sp.view = VIEW_EMPTY;
            build_empty();
            lv_obj_set_hidden(sp.blocks, true);
            lv_obj_set_hidden(sp.empty, false);
        }
        return;
    }
    if (sp.view != VIEW_LIVE) {
        sp.view = VIEW_LIVE;
        lv_obj_set_hidden(sp.blocks, false);
        lv_obj_set_hidden(sp.empty, true);
        lv_obj_clean(sp.empty);
    }
    bool stale = info.freshness != REC_FRESH;
    if (!sp.have_stale || stale != sp.stale) {   /* late data is dimmed, as on the other pages */
        sp.have_stale = true;
        sp.stale = stale;
        lv_obj_set_style_opa(sp.blocks, stale ? STALE_OPA : LV_OPA_COVER, 0);
    }

    layout_mode_t mode = mode_of(sp.settings);
    bool mode_changed = mode != sp.mode;
    if (mode_changed) {
        apply_mode(mode);
    }
    bool trends = mode == MODE_TRENDS;
    bool fahrenheit = weather_use_fahrenheit(sp.settings);

    for (int i = 0; i < SLOT_COUNT; i++) {
        content_t c = content_of(trends, i);
        if (sp.shown[i] != c) {   /* a different block in this slot: start it again */
            if (sp.shown[i] == C_DISKS) {
                sp.disk_list = nullptr;
            }
            lv_obj_clean(sp.slot[i]);
            sp.graph[i] = nullptr;
            sp.have_sig[i] = false;
            sp.shown[i] = c;
        }
        if (c == C_DISKS) {
            disks_t d = disks_of(&sp.sys);
            if (!sp.have_sig[i] || memcmp(&sp.disks_sig, &d, sizeof d) != 0) {
                sp.disks_sig = d;
                sp.have_sig[i] = true;
                build_disks(sp.slot[i], &d);
            }
        } else if (SUBJECT[c] == SUBJ_NET) {
            net_t n = net_of(&sp.sys);
            if (!sp.have_sig[i] || memcmp(&sp.net_sig, &n, sizeof n) != 0) {
                sp.net_sig = n;
                sp.have_sig[i] = true;
                build_net(sp.slot[i], i, &n, c == C_NET_NUM ? NET_NUMBERS : c == C_NET_LINES ? NET_LINES : NET_TREND);
            }
        } else {   /* a block is redrawn only when something it shows changed */
            subject_t sj = SUBJECT[c];
            gauge_t g = sj == SUBJ_CPU ? cpu_gauge(&sp.sys, fahrenheit)
                      : sj == SUBJ_GPU ? gpu_gauge(&sp.sys, fahrenheit)
                                       : mem_gauge(&sp.sys);
            if (!sp.have_sig[i] || memcmp(&sp.gauge_sig[i], &g, sizeof g) != 0) {
                sp.gauge_sig[i] = g;
                sp.have_sig[i] = true;
                bool number = c == C_CPU_NUM || c == C_GPU_NUM || c == C_MEM_NUM;
                if (trends && i < SLOT_MEM) {
                    build_trend(sp.slot[i], i, &g);
                } else if (number) {
                    build_number(sp.slot[i], i, &g,
                                 sj == SUBJ_CPU ? SYS_SERIES_CPU : sj == SUBJ_GPU ? SYS_SERIES_GPU : SYS_SERIES_MEM);
                } else {
                    build_gauge(sp.slot[i], i, &g);
                }
            }
        }
    }

    /* The graphs move with every sample, whatever else stayed the same. */
    for (int i = 0; i < SLOT_COUNT; i++) {
        if (sp.graph[i] && graph_load(i, sp.graph_series[i], sp.graph_hi[i])) {
            lv_obj_invalidate(sp.graph[i]);
        }
    }
    if (sp.edit && mode_changed) {
        edit_render();
    }
}
