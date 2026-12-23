#include "system_page.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "block.h"
#include "chart.h"
#include "controls.h"
#include "home_rows.h"
#include "layout.h"
#include "pages.h"
#include "records.h"
#include "shell.h"
#include "state_view.h"
#include "system/sysview.h"
#include "text.h"
#include "weather/weather.h"

/* Inside a block, measured from its top left corner. */
constexpr int LEFT = 23;
constexpr int RIGHT = 23;            /* of the right-aligned words of a main block */
constexpr int SIDE_RIGHT = 24;       /* and of the disks and the network */
constexpr int NAME_Y = 41;
constexpr int NUMBER_Y = 143;
constexpr int SIGN_GAP = 4;
constexpr int LINE_Y = 185;
constexpr int PLOT_ABOVE = 7;        /* room above 100 percent for the line and its glow, */
constexpr int PLOT_BELOW = 42;       /* and below 0, so that a quiet line stays clear of "Last minute" */

constexpr int DISKS_NAME_Y = 38;
constexpr int DISKS_TOP = 19;        /* the list is spread from here, its title first, */
/* to Heights.disks_bottom */
constexpr int DISKS_TITLE_H = 24;
constexpr int DISKS_ROW_H = 29;
constexpr int DISKS_ROW_BASE = 22;   /* from the top of a row to the line its letters stand on */
constexpr int DISKS_BAR_H = 12;
constexpr int DISKS_GRID_Y = 86;
constexpr int DISKS_GRID_STEP = 40;
constexpr int DISKS_GRID_GAP = 18;
constexpr int DISKS_GRID_NAME_W = 40;
constexpr int DISKS_NAME_W = 130;

constexpr int NET_NAME_Y = 38;
constexpr int NET_VALUE_Y = 95;
constexpr int NET_ICON_Y = 75;
constexpr int NET_ICON_GAP = 8;

enum { CPU, GPU, MEMORY, PART_COUNT };

/* What grows when the title bar is away and the blocks are higher (layout.h). */
typedef struct {
    int16_t caption, plot_h;
    int16_t disks_bottom;
    int16_t shape_low;           /* the loading shape of the chart */
} heights_t;

static const heights_t HEIGHTS[2] = {
    [true] = {358, 157, 221, 262},
    [false] = {402, 195, 265, 306},
};

/* A layout is built once and stays until one of these changes. */
typedef struct {
    sys_view_state_t state;
    bool             bar;          /* the title bar stands over the page */
    bool             has_gpu;
    bool             hot[2];       /* CPU, GPU */
    uint8_t          disks;
} layout_key_t;

typedef struct {
    lv_obj_t    *chart, *number, *sign, *aside, *line;
    style_ramp_t ramp;
    int          x;                /* of the number */
} part_t;

static struct {
    settings_t  *settings;
    lv_obj_t    *page;
    layout_key_t key;
    bool         built;
    bool         started;
    uint32_t     start_ms;
    part_t       part[PART_COUNT];
    struct {
        lv_obj_t *name, *value, *bar;
    } disk[TELEMETRY_DISKS_MAX];
    lv_obj_t    *ping, *down, *up, *up_icon;
    bool         hot[2];
    sys_rec_t    sys;              /* too large for the ui task's stack */
    uint16_t     version;
    bool         have;
} sp;

/* A page while it is built. */
typedef struct {
    block_t blocks[BLOCK_MAX];
    int     count;
} canvas_t;

/* ---- helpers ---- */

static const layout_grid_t *grid(void)
{
    return layout_grid(sp.key.bar);
}

static bool old(void)
{
    return sp.key.state == SYS_VIEW_OLD;
}

/* A colour as it is written: half as strong on old data. */
static lv_color_t ink(lv_color_t color)
{
    return old() ? style_dim(color, STYLE_BACKGROUND) : color;
}

static void add_block(canvas_t *c, layout_rect_t at, block_look_t look)
{
    c->blocks[c->count++] = (block_t){.at = at, .look = look, .radius = GRID_BLOCK_RADIUS, .dim = old()};
}

static void add_shape(canvas_t *c, int x, int y, int w, int h)
{
    c->blocks[c->count++] = state_view_shape(x, y, w, h, false);
}

static lv_obj_t *words(int x, int baseline, lv_text_align_t align, style_text_t style, lv_color_t color, const char *text)
{
    lv_obj_t *label = text_create(sp.page, style, ink(color), text);
    text_place(label, x, baseline, align);
    return label;
}

/* ---- CPU, GPU and memory ---- */

static void build_part(canvas_t *c, int which, layout_rect_t at)
{
    static const char *const NAMES[PART_COUNT] = {[CPU] = "CPU", [GPU] = "GPU", [MEMORY] = "Memory"};
    const style_ramp_t ramps[PART_COUNT] = {[CPU] = STYLE_CPU, [GPU] = STYLE_GPU, [MEMORY] = STYLE_MEMORY};
    part_t *p = &sp.part[which];
    bool hot = which != MEMORY && sp.key.hot[which];
    bool loading = sp.key.state == SYS_VIEW_LOADING;
    lv_color_t quiet = hot ? STYLE_QUIET_LIT : STYLE_QUIET;

    add_block(c, at, hot ? BLOCK_WARNING : BLOCK_NORMAL);
    words(at.x + LEFT, at.y + NAME_Y, LV_TEXT_ALIGN_LEFT, STYLE_BODY, STYLE_TEXT, NAMES[which]);
    if (loading) {
        add_shape(c, at.x + LEFT, at.y + 66, 150, 80);
        add_shape(c, at.x + LEFT, at.y + 164, 180, 24);
        add_shape(c, at.x + LEFT, at.y + HEIGHTS[sp.key.bar].shape_low, at.w - LEFT - RIGHT, 70);
        return;
    }
    p->ramp = hot ? STYLE_HOT : ramps[which];
    p->x = at.x + LEFT;
    int plot_h = HEIGHTS[sp.key.bar].plot_h;
    p->chart = chart_create(sp.page, at.x + 1, at.y + at.h - 1 - plot_h, at.w - 2, plot_h, CHART_GLOW);
    LV_ASSERT_MSG(p->chart != nullptr, "no memory for a chart of the System page");
    chart_clip(p->chart, GRID_BLOCK_RADIUS - 1, GRID_BLOCK_RADIUS - 1);
    p->aside = words(at.x + at.w - RIGHT, at.y + NAME_Y, LV_TEXT_ALIGN_RIGHT, STYLE_BODY, hot ? STYLE_WARNING : quiet, "");
    p->number = words(p->x, at.y + NUMBER_Y, LV_TEXT_ALIGN_LEFT, STYLE_BIGGEST, STYLE_TEXT, "");
    p->sign = words(p->x, at.y + NUMBER_Y, LV_TEXT_ALIGN_LEFT, STYLE_TITLE, STYLE_TEXT, "");
    p->line = words(p->x, at.y + LINE_Y, LV_TEXT_ALIGN_LEFT, STYLE_BODY, STYLE_TEXT, "");
    words(p->x, at.y + HEIGHTS[sp.key.bar].caption, LV_TEXT_ALIGN_LEFT, STYLE_LABEL, STYLE_TEXT, "Last minute");
}

static void refresh_part(int which, sys_series_t series, opt_f32_t load, const char *aside, const char *line)
{
    part_t *p = &sp.part[which];
    char number[8];
    sysview_fmt_percent(number, sizeof number, load);
    text_set(p->number, number);
    text_set(p->sign, load.valid ? "%" : "");
    lv_obj_update_layout(p->number);
    int x = p->x + (int)lv_obj_get_width(p->number) + STYLE_BIGGEST.spacing + SIGN_GAP;   /* the sign follows the number */
    if (lv_obj_get_x_aligned(p->sign) != x) {
        lv_obj_set_x(p->sign, x);
    }
    text_set(p->aside, aside);
    text_set(p->line, line);

    float values[SYS_HISTORY_LEN];
    size_t gap = SYS_HISTORY_LEN - sp.sys.hist.count;   /* the newest value is always at the right end */
    for (size_t i = 0; i < SYS_HISTORY_LEN; i++) {
        values[i] = NAN;
        if (i >= gap) {
            (void)sys_history_get(&sp.sys.hist, series, i - gap, &values[i]);
        }
    }
    float percent = 100.0f / (float)(HEIGHTS[sp.key.bar].plot_h - PLOT_ABOVE - PLOT_BELOW);   /* of one pixel */
    chart_set(p->chart, &(chart_data_t){.values = values, .count = SYS_HISTORY_LEN, .low = -PLOT_BELOW * percent,
                                        .high = 100 + PLOT_ABOVE * percent, .base = NAN,
                                        .color = p->ramp, .dim = old()});
}

/* "65°", with words when it is too hot; "" without a sensor. */
static void temperature(char *buf, size_t n, opt_f32_t celsius, bool hot)
{
    buf[0] = '\0';
    if (celsius.valid) {
        int degrees = weather_degrees((int16_t)lroundf(celsius.v * 10.0f), weather_use_fahrenheit(sp.settings));
        snprintf(buf, n, "%s%d\xC2\xB0", hot ? "Too hot, " : "", degrees);
    }
}

static void refresh_parts(void)
{
    const sys_rec_t *s = &sp.sys;
    char aside[32], line[32];
    temperature(aside, sizeof aside, s->cpu_temp, sp.key.hot[CPU]);
    sysview_cpu_line(line, sizeof line, s->cpu_clock, s->cpu_power);
    refresh_part(CPU, SYS_SERIES_CPU, s->cpu_usage, aside, line);
    if (sp.key.has_gpu) {
        temperature(aside, sizeof aside, s->gpu_temp, sp.key.hot[GPU]);
        sysview_vram_line(line, sizeof line, s->vram_used, s->vram_total);
        refresh_part(GPU, SYS_SERIES_GPU, s->gpu_usage, aside, line);
    }
    sysview_memory_size(aside, sizeof aside, s->ram_total);
    sysview_free_line(line, sizeof line, s->ram_used, s->ram_total);
    refresh_part(MEMORY, SYS_SERIES_MEM, telemetry_ram_percent(s), aside, line);
}

static void build_parts(canvas_t *c)
{
    const layout_rect_t all = grid()->system_main;
    int count = sp.key.has_gpu ? 3 : 2;
    int w = sp.key.has_gpu ? GRID_SYSTEM_W3 : GRID_SYSTEM_W2;
    for (int i = 0; i < count; i++) {
        int x = all.x + i * (w + GRID_GAP);
        int which = i == 0 ? CPU : sp.key.has_gpu && i == 1 ? GPU : MEMORY;
        int width = i == count - 1 ? all.x + all.w - x : w;   /* the last one ends with the room */
        build_part(c, which, (layout_rect_t){(int16_t)x, all.y, (int16_t)width, all.h});
    }
}

/* ---- disks ---- */

/* One drive: its name at `x`, its percent ending at `right`. */
static void build_disk(int i, int x, int right, int baseline, style_text_t style, lv_color_t name, int name_w)
{
    sp.disk[i].name = words(x, baseline, LV_TEXT_ALIGN_LEFT, style, name, "");
    text_limit(sp.disk[i].name, name_w);
    sp.disk[i].value = words(right, baseline, LV_TEXT_ALIGN_RIGHT, style, STYLE_TEXT, "");
}

static void build_disks(canvas_t *c)
{
    const layout_rect_t at = grid()->system_disks;
    int x = at.x + LEFT, right = at.x + at.w - SIDE_RIGHT, w = right - x;
    add_block(c, at, BLOCK_NORMAL);
    words(x, at.y + DISKS_NAME_Y, LV_TEXT_ALIGN_LEFT, STYLE_LABEL, STYLE_QUIET, "Disks used");
    if (sp.key.state == SYS_VIEW_LOADING) {
        for (int i = 0; i < 3; i++) {
            add_shape(c, x, at.y + 70 + i * 56, w, 26);
        }
        return;
    }
    int count = sp.key.disks;
    sys_disks_form_t form = sysview_disks_form((size_t)count);
    if (form == SYS_DISKS_NONE) {
        words(x, at.y + DISKS_GRID_Y, LV_TEXT_ALIGN_LEFT, STYLE_BODY, STYLE_TEXT, "--");
    } else if (form == SYS_DISKS_GRID) {
        int column = (w - DISKS_GRID_GAP) / 2;
        for (int i = 0; i < count; i++) {
            int left = x + (i % 2) * (column + DISKS_GRID_GAP);
            build_disk(i, left, left + column, at.y + DISKS_GRID_Y + (i / 2) * DISKS_GRID_STEP, STYLE_LABEL, STYLE_QUIET,
                       DISKS_GRID_NAME_W);
        }
    } else {
        bool bars = form == SYS_DISKS_BARS;
        int items = 1 + count * (bars ? 2 : 1);
        int filled = DISKS_TITLE_H + count * (DISKS_ROW_H + (bars ? DISKS_BAR_H : 0));
        float gap = (float)(HEIGHTS[sp.key.bar].disks_bottom - DISKS_TOP - filled) / (float)(items - 1);
        float y = (float)(at.y + DISKS_TOP + DISKS_TITLE_H) + gap;
        for (int i = 0; i < count; i++) {
            build_disk(i, x, right, (int)lroundf(y) + DISKS_ROW_BASE, STYLE_BODY, STYLE_TEXT, DISKS_NAME_W);
            y += DISKS_ROW_H + gap;
            if (bars) {
                sp.disk[i].bar = controls_bar(sp.page, w, 0, STYLE_CPU);
                lv_obj_set_pos(sp.disk[i].bar, x, (int)lroundf(y));
                lv_obj_set_style_bg_color(sp.disk[i].bar, ink(STYLE_TRACK), 0);
                y += DISKS_BAR_H + gap;
            }
        }
    }
}

static void refresh_disks(void)
{
    for (int i = 0; i < sp.key.disks; i++) {
        const telemetry_disk_t *d = &sp.sys.disks[i];
        bool full = sysview_disk_full(d->used_pct);
        char value[8];
        snprintf(value, sizeof value, "%d%%", sysview_pct(d->used_pct));
        text_set(sp.disk[i].name, d->id);
        text_set(sp.disk[i].value, value);
        text_set_color(sp.disk[i].value, ink(full ? STYLE_WARNING : STYLE_TEXT));
        if (sp.disk[i].bar != nullptr) {
            style_ramp_t ramp = full ? (style_ramp_t){STYLE_WARNING, STYLE_WARNING} : STYLE_CPU;
            controls_bar_set(sp.disk[i].bar, sysview_pct(d->used_pct),
                             old() ? style_dim_ramp(ramp, STYLE_BACKGROUND) : ramp);
        }
    }
}

/* ---- network ---- */

static void build_network(canvas_t *c)
{
    const layout_rect_t at = grid()->system_network;
    int x = at.x + LEFT, right = at.x + at.w - SIDE_RIGHT;
    add_block(c, at, BLOCK_NORMAL);
    words(x, at.y + NET_NAME_Y, LV_TEXT_ALIGN_LEFT, STYLE_LABEL, STYLE_QUIET, "MB/s");
    if (sp.key.state == SYS_VIEW_LOADING) {
        add_shape(c, x, at.y + 70, right - x, 26);
        return;
    }
    sp.ping = words(right, at.y + NET_NAME_Y, LV_TEXT_ALIGN_RIGHT, STYLE_LABEL, STYLE_QUIET, "");
    lv_obj_t *down = icon_create(sp.page, ICON_DOWN, STYLE_ICON_24, ink(STYLE_TEXT));
    lv_obj_set_pos(down, x, at.y + NET_ICON_Y);
    sp.down = words(x + STYLE_ICON_24 + NET_ICON_GAP, at.y + NET_VALUE_Y, LV_TEXT_ALIGN_LEFT, STYLE_BODY, STYLE_TEXT, "");
    sp.up_icon = icon_create(sp.page, ICON_UPL, STYLE_ICON_24, ink(STYLE_TEXT));
    lv_obj_set_y(sp.up_icon, at.y + NET_ICON_Y);
    sp.up = words(right, at.y + NET_VALUE_Y, LV_TEXT_ALIGN_RIGHT, STYLE_BODY, STYLE_TEXT, "");
}

static void refresh_network(void)
{
    char text[24];
    sysview_fmt_ping(text, sizeof text, sp.sys.ping_ms);
    text_set(sp.ping, text);
    sysview_fmt_rate(text, sizeof text, sp.sys.net_rx);
    text_set(sp.down, text);
    sysview_fmt_rate(text, sizeof text, sp.sys.net_tx);
    text_set(sp.up, text);
    int right = grid()->system_network.x + grid()->system_network.w - SIDE_RIGHT;
    int x = right - text_width(STYLE_BODY, text) - NET_ICON_GAP - STYLE_ICON_24;   /* the arrow stays beside its number */
    if (lv_obj_get_x_aligned(sp.up_icon) != x) {
        lv_obj_set_x(sp.up_icon, x);
    }
}

/* ---- the page ---- */

static void build(void)
{
    canvas_t c = {};
    lv_obj_clean(sp.page);
    memset(sp.part, 0, sizeof sp.part);
    memset(sp.disk, 0, sizeof sp.disk);
    if (sp.key.state == SYS_VIEW_GONE) {
        add_block(&c, grid()->page, BLOCK_NORMAL);
        state_view_message(sp.page, &(state_view_message_t){
                                        .at = grid()->page,
                                        .sentence = "PC is not connected",
                                        .hint = "This page fills in by itself when your PC is on and the app is running.",
                                        .icon = ICON_PC});
    } else {
        build_parts(&c);
        build_disks(&c);
        build_network(&c);
    }
    block_page_set(sp.page, c.blocks, (size_t)c.count);
}

/* Each part keeps its own warning, by the rule and the limit of Home. */
static void judge_heat(bool linked)
{
    int limit = settings_pc_hot_degrees(sp.settings);
    const opt_f32_t temp[2] = {[CPU] = sp.sys.cpu_temp, [GPU] = sp.sys.gpu_temp};
    for (int i = 0; i < 2; i++) {
        sp.hot[i] = linked && temp[i].valid && home_hot(sp.hot[i], (int)lroundf(temp[i].v), limit);
    }
}

/* Old data says how old it is in the middle of the title bar. */
static void refresh_note(sys_view_state_t state, uint32_t age_ms)
{
    char note[32] = "";
    bool stale = state == SYS_VIEW_OLD;
    if (stale) {
        snprintf(note, sizeof note, "Updated %u s ago", (unsigned)(age_ms / 1000));
    }
    shell_bar_note(PAGE_SYSTEM, note, stale);
}

void system_page_build(lv_obj_t *tile, settings_t *settings)
{
    sp.settings = settings;
    sp.built = sp.started = sp.have = false;
    sp.hot[CPU] = sp.hot[GPU] = false;
    lv_obj_set_scrollable(tile, false);
    lv_obj_set_style_pad_all(tile, 0, 0);
    sp.page = block_page_create(tile);
    LV_ASSERT_MSG(sp.page != nullptr, "no memory for the System page");
}

void system_page_refresh(const store_t *store, uint32_t now_ms)
{
    if (sp.page == nullptr) {
        return;
    }
    if (!sp.started) {
        sp.started = true;
        sp.start_ms = now_ms;
    }
    store_info_t info = {};
    bool heard = store_info(store, STORE_SYS, now_ms, &info) && info.src != SRC_NONE;
    if (heard && (!sp.have || sp.version != info.version)) {
        sp.have = store_read(store, STORE_SYS, &sp.sys, sizeof sp.sys, now_ms, &info);
        sp.version = info.version;
    }
    sys_view_state_t state = sysview_state(heard && sp.have, info.freshness, now_ms - sp.start_ms);
    bool linked = state == SYS_VIEW_LIVE || state == SYS_VIEW_OLD;
    judge_heat(linked);   /* also while hidden: the rule remembers */
    refresh_note(state, info.age_ms);   /* also while hidden: the bar over the page depends on it */
    bool bar = shell_bar_on(PAGE_SYSTEM);
    if (sp.built && bar == sp.key.bar && !lv_obj_is_visible(sp.page)) {
        return;
    }

    layout_key_t key;
    memset(&key, 0, sizeof key);   /* compared byte by byte, padding included */
    key.state = state;
    key.bar = bar;
    if (linked) {
        key.has_gpu = sysview_has_gpu(&sp.sys);
        key.hot[CPU] = sp.hot[CPU];
        key.hot[GPU] = sp.hot[GPU];
        key.disks = sp.sys.disk_count < TELEMETRY_DISKS_MAX ? sp.sys.disk_count : TELEMETRY_DISKS_MAX;
    } else {
        key.has_gpu = state == SYS_VIEW_LOADING;   /* the usual layout, until the PC says otherwise */
    }
    if (!sp.built || memcmp(&key, &sp.key, sizeof key) != 0) {
        sp.key = key;
        sp.built = true;
        build();
    }
    if (linked) {
        refresh_parts();
        refresh_disks();
        refresh_network();
    }
}
