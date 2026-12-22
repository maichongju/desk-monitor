/* Home: the PC. */
#include "home_blocks.h"

#include <math.h>
#include <stdio.h>

#include "chart.h"
#include "text.h"

constexpr int PLOT_H = 112;
constexpr int HOT_FIRST_X = 251;    /* the lit row: its words, then two charts */
constexpr int HOT_SECOND_X = 506;
constexpr int HOT_W = 241;

typedef struct {
    sys_series_t series;
    lv_obj_t    *chart, *number, *sign, *aside;
    int          x;                 /* of the number */
    style_ramp_t ramp;
} part_t;

static struct {
    part_t    part[2];
    lv_obj_t *hot, *limit;          /* the temperatures of the lit row; nullptr when it is not lit */
    bool      dim;
} pc;

/* One half: a name, its temperature, the percentage and the last minute. `x` is the left end of the chart. */
static void build_part(home_canvas_t *c, part_t *p, int x, int y, int w, int h, home_ink_t ink, lv_color_t aside)
{
    static const char *const NAMES[SYS_SERIES_COUNT] = {[SYS_SERIES_CPU] = "CPU", [SYS_SERIES_GPU] = "GPU", [SYS_SERIES_MEM] = "Memory"};
    p->chart = chart_create(c->page, x, y + h - 1 - PLOT_H, w, PLOT_H, CHART_GLOW);
    p->x = x + 19;
    text_set(home_words(c, x + 22, y + 39, LV_TEXT_ALIGN_LEFT, STYLE_BODY, ink.text), NAMES[p->series]);
    p->aside = home_words(c, x + w - 20, y + 39, LV_TEXT_ALIGN_RIGHT, STYLE_BODY, aside);
    p->number = home_words(c, p->x, y + 118, LV_TEXT_ALIGN_LEFT, STYLE_VALUE, ink.text);
    p->sign = home_words(c, p->x, y + 118, LV_TEXT_ALIGN_LEFT, STYLE_TITLE, ink.text);
}

static void set_parts(bool has_gpu, bool dim)
{
    pc.dim = dim;
    pc.hot = nullptr;
    pc.limit = nullptr;
    pc.part[0] = (part_t){.series = SYS_SERIES_CPU, .ramp = STYLE_CPU};
    pc.part[1] = has_gpu ? (part_t){.series = SYS_SERIES_GPU, .ramp = STYLE_GPU}
                         : (part_t){.series = SYS_SERIES_MEM, .ramp = STYLE_MEMORY};
}

void home_pc_build(home_canvas_t *c, layout_rect_t at, home_data_t data, bool has_gpu)
{
    bool dim = data == HOME_DATA_OLD;
    home_ink_t ink = home_ink(data, STYLE_QUIET);
    int w = (at.w - GRID_GAP) / 2;
    set_parts(has_gpu, dim);
    for (int i = 0; i < 2; i++) {
        layout_rect_t half = {(int16_t)(at.x + i * (w + GRID_GAP)), at.y, (int16_t)w, at.h};
        home_block(c, half, BLOCK_NORMAL, GRID_BLOCK_RADIUS, dim);
        build_part(c, &pc.part[i], half.x + 1, at.y, w - 2, at.h, ink, ink.quiet);
        chart_clip(pc.part[i].chart, GRID_BLOCK_RADIUS - 1, GRID_BLOCK_RADIUS - 1);
    }
}

void home_pc_build_hot(home_canvas_t *c, layout_rect_t at, home_data_t data, const home_rows_t *rows, bool has_gpu)
{
    bool dim = data == HOME_DATA_OLD;
    home_ink_t ink = home_ink(data, STYLE_QUIET_LIT);
    lv_color_t warning = dim ? style_dim(STYLE_WARNING, STYLE_BACKGROUND) : STYLE_WARNING;
    set_parts(has_gpu, dim);
    home_block(c, at, BLOCK_WARNING, GRID_BLOCK_RADIUS, dim);
    text_set(home_words(c, at.x + 25, at.y + 45, LV_TEXT_ALIGN_LEFT, STYLE_TITLE, ink.text),
             rows->hot_gpu ? "GPU is too hot" : "CPU is too hot");
    pc.hot = home_words(c, at.x + 25, at.y + 153, LV_TEXT_ALIGN_LEFT, STYLE_BIGGEST, warning);
    pc.limit = home_words(c, at.x + 25, at.y + 207, LV_TEXT_ALIGN_LEFT, STYLE_BODY, ink.quiet);
    int hot_part = rows->hot_gpu ? 1 : 0;
    pc.part[hot_part].ramp = STYLE_HOT;
    for (int i = 0; i < 2; i++) {
        build_part(c, &pc.part[i], at.x + (i == 0 ? HOT_FIRST_X : HOT_SECOND_X), at.y, HOT_W, at.h, ink,
                   i == hot_part ? warning : ink.quiet);
    }
    chart_clip(pc.part[1].chart, 0, GRID_BLOCK_RADIUS - 1);
}

static void refresh_part(part_t *p, const sys_rec_t *sys, opt_f32_t value, opt_f32_t temperature, bool fahrenheit)
{
    char words[16] = "--";
    if (value.valid) {
        snprintf(words, sizeof words, "%d", (int)lroundf(value.v));
    }
    text_set(p->number, words);
    text_set(p->sign, value.valid ? "%" : "");
    lv_obj_update_layout(p->number);
    int x = p->x + (int)lv_obj_get_width(p->number) + STYLE_VALUE.spacing + 4;   /* the sign follows the number */
    if (lv_obj_get_x_aligned(p->sign) != x) {
        lv_obj_set_x(p->sign, x);
    }
    words[0] = '\0';
    if (temperature.valid) {
        snprintf(words, sizeof words, "%d\xC2\xB0", weather_degrees((int16_t)lroundf(temperature.v * 10.0f), fahrenheit));
    }
    text_set(p->aside, words);

    float values[SYS_HISTORY_LEN];
    size_t gap = SYS_HISTORY_LEN - sys->hist.count;   /* the newest value is always at the right end */
    for (size_t i = 0; i < SYS_HISTORY_LEN; i++) {
        values[i] = NAN;
        if (i >= gap) {
            (void)sys_history_get(&sys->hist, p->series, i - gap, &values[i]);
        }
    }
    chart_set(p->chart, &(chart_data_t){.values = values, .count = SYS_HISTORY_LEN, .low = 0, .high = 100, .base = NAN,
                                        .color = p->ramp, .dim = pc.dim});
}

void home_pc_refresh(const sys_rec_t *sys, const home_rows_t *rows, bool fahrenheit)
{
    refresh_part(&pc.part[0], sys, sys->cpu_usage, sys->cpu_temp, fahrenheit);
    if (pc.part[1].series == SYS_SERIES_GPU) {
        refresh_part(&pc.part[1], sys, sys->gpu_usage, sys->gpu_temp, fahrenheit);
    } else {
        refresh_part(&pc.part[1], sys, telemetry_ram_percent(sys), (opt_f32_t){}, fahrenheit);
    }
    if (pc.hot != nullptr) {
        opt_f32_t hot = rows->hot_gpu ? sys->gpu_temp : sys->cpu_temp;   /* there, or the row would not be lit */
        char words[24];
        snprintf(words, sizeof words, "%d\xC2\xB0", weather_degrees((int16_t)lroundf(hot.v * 10.0f), fahrenheit));
        text_set(pc.hot, words);
        snprintf(words, sizeof words, "Limit %d\xC2\xB0", weather_degrees((int16_t)(rows->hot_limit * 10), fahrenheit));
        text_set(pc.limit, words);
    }
}
