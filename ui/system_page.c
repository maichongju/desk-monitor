#include "system_page.h"

#include <stdio.h>
#include <string.h>

#include "records.h"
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

typedef enum : uint8_t { SLOT_CPU, SLOT_GPU, SLOT_MEM, SLOT_DISKS, SLOT_COUNT } slot_t;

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

typedef enum : uint8_t { VIEW_NONE, VIEW_EMPTY, VIEW_LIVE } view_t;

static struct {
    settings_t *settings;
    lv_obj_t   *root, *blocks, *empty;
    lv_obj_t   *slot[SLOT_COUNT];
    lv_obj_t   *disk_list;
    int32_t     disk_scroll;
    gauge_t     gauge_sig[SLOT_COUNT];
    disks_t     disks_sig;
    bool        have_sig[SLOT_COUNT];
    view_t      view;
    bool        stale, have_stale;
    sys_rec_t   sys;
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

/* ---- drawing ---- */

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
    lv_obj_t *num = text(blk, FONT_HERO, COL_TEXT, digits);
    lv_obj_t *pc = text(blk, FONT_TEXT, COL_DIM, "%");
    lv_obj_update_layout(num);
    lv_obj_update_layout(pc);
    constexpr int GAP = 4;
    int total = lv_obj_get_width(num) + GAP + lv_obj_get_width(pc);
    int x = BLOCK_W / 2 - total / 2;
    int ascent = FONT_HERO->line_height - FONT_HERO->base_line;
    int top = RING_CY + FONT_HERO->cap_height / 2 - ascent;   /* the digits sit centred on the ring */
    lv_obj_set_pos(num, x, top);
    int baseline = top + FONT_HERO->line_height - FONT_HERO->base_line;
    lv_obj_set_pos(pc, x + lv_obj_get_width(num) + GAP, baseline - (FONT_TEXT->line_height - FONT_TEXT->base_line));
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

static void build_chips(lv_obj_t *blk, const gauge_t *g)
{
    lv_obj_t *row = row_box(blk, 22);
    lv_obj_set_height(row, CHIPS_H);
    lv_obj_set_pos(row, 0, CHIPS_Y);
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

static void build_gauge(lv_obj_t *blk, const gauge_t *g)
{
    lv_obj_clean(blk);
    if (!g->have) {   /* the slot stays empty and keeps its place */
        return;
    }
    icon(blk, g->icon, 24, COL_DIM);
    lv_obj_set_pos(lv_obj_get_child(blk, -1), 0, (HEAD_H - 24) / 2);
    lv_obj_t *name = text(blk, FONT_TEXT, COL_DIM, g->name);
    centre_line(name, FONT_TEXT, 32, HEAD_H / 2);
    build_ring(blk, g);
    if (g->has_bar) {
        build_bar(blk, g);
    }
    if (g->has_temp || g->has_clock || g->has_free) {
        build_chips(blk, g);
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

/* ---- the page ---- */

void system_page_build(lv_obj_t *tile, settings_t *settings)
{
    memset(&sp, 0, sizeof sp);
    sp.settings = settings;
    lv_obj_set_scrollable(tile, false);
    lv_obj_set_style_pad_all(tile, 0, 0);
    sp.root = box(tile, 0, LAYOUT_BAR_H, LAYOUT_SCREEN_W, LAYOUT_AREA_H);
    sp.blocks = box(sp.root, 0, 0, LAYOUT_SCREEN_W, LAYOUT_AREA_H);
    for (int i = 0; i < SLOT_COUNT; i++) {
        sp.slot[i] = box(sp.blocks, LAYOUT_MARGIN + i * BLOCK_STEP, BLOCK_Y, BLOCK_W, BLOCK_H);
    }
    sp.empty = box(sp.root, 0, 0, LAYOUT_SCREEN_W, LAYOUT_AREA_H);
    lv_obj_set_hidden(sp.blocks, true);
    lv_obj_set_hidden(sp.empty, true);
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

    bool fahrenheit = weather_use_fahrenheit(sp.settings);
    gauge_t g[SLOT_MEM + 1];
    memset(g, 0, sizeof g);
    g[SLOT_CPU] = cpu_gauge(&sp.sys, fahrenheit);
    g[SLOT_GPU] = gpu_gauge(&sp.sys, fahrenheit);
    g[SLOT_MEM] = mem_gauge(&sp.sys);
    for (int i = SLOT_CPU; i <= SLOT_MEM; i++) {   /* a block is redrawn only when something it shows changed */
        if (!sp.have_sig[i] || memcmp(&sp.gauge_sig[i], &g[i], sizeof g[i]) != 0) {
            sp.gauge_sig[i] = g[i];
            sp.have_sig[i] = true;
            build_gauge(sp.slot[i], &g[i]);
        }
    }
    disks_t d = disks_of(&sp.sys);
    if (!sp.have_sig[SLOT_DISKS] || memcmp(&sp.disks_sig, &d, sizeof d) != 0) {
        sp.disks_sig = d;
        sp.have_sig[SLOT_DISKS] = true;
        build_disks(sp.slot[SLOT_DISKS], &d);
    }
}
