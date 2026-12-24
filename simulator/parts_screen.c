#include "parts_screen.h"

#include "block.h"
#include "chart.h"
#include "controls.h"
#include "ring.h"
#include "state_view.h"
#include "text.h"
#include "weather_picture.h"

#include <math.h>
#include <stdio.h>

constexpr int VALUES = 14;     /* a chart here has as many values as in the mockup */
constexpr int DAY = 160;       /* and a price chart as many as a day of trading */

static lv_obj_t *page;
static block_t   blocks[BLOCK_MAX];
static size_t    block_count;

/* What parts_screen_tick() moves. */
typedef struct {
    lv_obj_t    *chart, *number;
    float        values[VALUES];
    style_ramp_t color;
} live_t;

static live_t    live[6];
static int       live_count;
static lv_obj_t *live_ring, *live_percent;
static int       ring_percent;
static int       turning = -1;   /* the block that changes its look, with what lies on it */
static block_look_t turning_looks[2];

/* ---- helpers ---- */

static void add_block(layout_rect_t at, block_look_t look, int radius)
{
    blocks[block_count++] = (block_t){.at = at, .look = look, .radius = (uint8_t)radius};
}

static layout_rect_t rect(int x, int y, int w, int h)
{
    return (layout_rect_t){(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h};
}

static void show_blocks(void)
{
    block_page_set(page, blocks, block_count);
}

static lv_obj_t *text(int x, int baseline, style_text_t style, lv_color_t color, const char *words)
{
    lv_obj_t *label = text_create(page, style, color, words);
    text_place(label, x, baseline, LV_TEXT_ALIGN_LEFT);
    return label;
}

static lv_obj_t *text_right(int x, int baseline, style_text_t style, lv_color_t color, const char *words)
{
    lv_obj_t *label = text_create(page, style, color, words);
    text_place(label, x, baseline, LV_TEXT_ALIGN_RIGHT);
    return label;
}

static lv_obj_t *icon(int x, int y, icon_t which, style_icon_t size, lv_color_t color)
{
    lv_obj_t *image = icon_create(page, which, size, color);
    lv_obj_set_pos(image, x, y);
    return image;
}

/* The mockup's own sample values, so the charts can be compared line by line. */
static void sample(float *out, int count, int seed, float base, float amp, float end)
{
    uint32_t a = (uint32_t)seed;
    for (int i = 0; i < count; i++) {
        a = (a * 9301 + 49297) % 233280;
        out[i] = base + ((float)a / 233280.0f - .5f) * amp;
    }
    out[count - 1] = end;
}

static void title_bar(const char *name)
{
    icon(24, 17, ICON_BACK, STYLE_ICON_24, STYLE_TEXT);
    text(56, 37, STYLE_BODY, STYLE_TEXT, name);
    text_right(1256, 37, STYLE_BODY, STYLE_TEXT, "17:48");
}

static void show_live(const live_t *l)
{
    chart_set(l->chart, &(chart_data_t){.values = l->values, .count = VALUES, .low = 0, .high = 100, .base = NAN, .color = l->color});
}

/* A chart that fills the bottom of a block, `left` and `right` telling which corners of the block it reaches. */
static live_t *add_live(int x, int y, int w, int h, bool left, bool right, style_ramp_t color, int seed, float base, float amp,
                        float end)
{
    live_t *l = &live[live_count++];
    l->color = color;
    l->number = nullptr;
    l->chart = chart_create(page, x, y, w, h, CHART_GLOW);
    chart_clip(l->chart, left ? GRID_BLOCK_RADIUS - 1 : 0, right ? GRID_BLOCK_RADIUS - 1 : 0);
    sample(l->values, VALUES, seed, base, amp, end);
    show_live(l);
    return l;
}

/* A number and its percent sign, which follows the number's width. */
static lv_obj_t *percent(int x, int baseline, style_text_t style, int value)
{
    char words[8];
    snprintf(words, sizeof words, "%d", value);
    lv_obj_t *number = text(x, baseline, style, STYLE_TEXT, words);
    lv_obj_t *sign = text_create(page, STYLE_TITLE, STYLE_TEXT, "%");
    lv_obj_update_layout(number);
    text_place(sign, x + (int)lv_obj_get_width(number) + style.spacing + 4, baseline, LV_TEXT_ALIGN_LEFT);
    return number;
}

/* ---- the sheets ---- */

static void sheet_blocks(void)
{
    static const char *const NAMES[] = {"Normal", "Chosen", "Lit", "Warning", "Focus time is up", "Snow, cloud, fog", "Rain, storm",
                                        "Sun",    "Night",  "No weather yet"};
    constexpr int W = 238;
    for (int i = 0; i < 10; i++) {
        layout_rect_t at = rect(16 + i % 5 * (W + GRID_GAP) - (i % 5 > 2 ? i % 5 - 2 : 0), 16 + i / 5 * 144, W, 130);
        bool weather = i >= BLOCK_SNOW, lit = i >= BLOCK_LIT && i <= BLOCK_FOCUS_UP;
        add_block(at, (block_look_t)i, i == BLOCK_CHOSEN ? GRID_TILE_RADIUS : GRID_BLOCK_RADIUS);
        text(at.x + 22, at.y + 40, STYLE_BODY, STYLE_TEXT, NAMES[i]);
        text(at.x + 22, at.y + 108, STYLE_LABEL, weather ? STYLE_QUIET_WEATHER : lit ? STYLE_QUIET_LIT : STYLE_QUIET, "Quiet text");
    }
    add_block(rect(16, 304, 238, 132), BLOCK_NORMAL, GRID_BLOCK_RADIUS);
    blocks[block_count - 1].dim = true;
    text(38, 344, STYLE_BODY, style_dim(STYLE_TEXT, STYLE_BACKGROUND), "Old data");
    text(38, 412, STYLE_LABEL, style_dim(STYLE_QUIET, STYLE_BACKGROUND), "Quiet text");
    add_block(rect(268, 304, 238, 132), BLOCK_NORMAL, GRID_BLOCK_RADIUS);
    blocks[block_count++] = state_view_shape(290, 326, 120, 22, false);
    blocks[block_count++] = state_view_shape(290, 362, 180, 46, false);
    add_block(rect(520, 304, 238, 132), BLOCK_UNKNOWN, GRID_BLOCK_RADIUS);
    blocks[block_count++] = state_view_shape(542, 326, 120, 22, true);
    blocks[block_count++] = state_view_shape(542, 362, 180, 46, true);
    add_block(rect(771, 304, 238, 61), BLOCK_MENU_TILE, GRID_TILE_RADIUS);
    add_block(rect(771, 375, 238, 61), BLOCK_MENU_FOCUS, GRID_TILE_RADIUS);
    text(791, 343, STYLE_BODY, STYLE_TEXT, "Menu tile");
    text(791, 414, STYLE_BODY, STYLE_TEXT, "Menu, focus");
    add_block(rect(1022, 304, 242, 61), BLOCK_ADD, GRID_TILE_RADIUS);
    add_block(rect(1022, 375, 242, 61), BLOCK_MENU, GRID_BLOCK_RADIUS);
    text(1042, 343, STYLE_BODY, STYLE_QUIET, "Empty place");
    text(1042, 414, STYLE_BODY, STYLE_TEXT, "Menu");
    show_blocks();
}

static void sheet_text(void)
{
    text(24, 32, STYLE_LABEL, STYLE_QUIET, "20 medium: Precipitation, 12.4 km/h, 7 Dec, \"quoted\" & (more) [x] {y} @ # $ * ~ ^ \xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2");
    text(24, 66, STYLE_BODY, STYLE_TEXT, "24 medium: Wednesday 30 September, -29\xC2\xB0, 100%");
    text(24, 106, STYLE_TITLE, STYLE_TEXT, "30 semibold: Freezing drizzle");
    text(24, 160, STYLE_LARGE, STYLE_TEXT, "44: 12h 30m, YYZ");
    text(24, 222, STYLE_SHORT, STYLE_TEXT, "56: No planes, 100%");
    text(22, 304, STYLE_VALUE, STYLE_TEXT, "80: 712450 left");
    text(20, 408, STYLE_BIGGEST, STYLE_TEXT, "-29\xC2\xB0");
    text(250, 408, STYLE_BIGGEST, STYLE_TEXT, "100%");
    text(560, 408, STYLE_BIGGEST, STYLE_TEXT, "1.5:0");
    text(690, 160, STYLE_CLOCK, STYLE_TEXT, "20:08");
    /* The number and its percent sign share a baseline. */
    percent(1090, 408, STYLE_BIGGEST, 71);
    percent(924, 408, STYLE_VALUE, 89);
    text(690, 304, STYLE_VALUE, STYLE_WARNING, "Paused");
    text(980, 304, STYLE_VALUE, STYLE_FAILED, "Failed");
    text_limit(text_create(page, STYLE_BODY, STYLE_TEXT, "Too long: bracket_v12_final_really_final_PETG"), 300);
    lv_obj_t *cut = lv_obj_get_child(page, -1);
    text_place(cut, 690, 222, LV_TEXT_ALIGN_LEFT);
    text(1050, 222, STYLE_BODY, STYLE_UP, "+0.14%");
    text(1150, 222, STYLE_BODY, STYLE_DOWN, "-0.30%");
}

static void sheet_icons(void)
{
    for (int i = 0; i < ICON_COUNT; i++) {
        icon(24 + i % 15 * 84, 24 + i / 15 * 108, (icon_t)i, STYLE_ICON_24, STYLE_QUIET);
        icon(18 + i % 15 * 84, 62 + i / 15 * 108, (icon_t)i, STYLE_ICON_36, STYLE_TEXT);
    }
}

static void sheet_icons_large(void)
{
    for (int i = 0; i < ICON_COUNT; i++) {
        icon(12 + i % 15 * 84, 16 + i / 15 * 108, (icon_t)i, STYLE_ICON_72, STYLE_TEXT);
    }
}

static void sheet_charts(void)
{
    static const struct {
        const char  *name, *aside, *under;
        int          value, seed;
        float        base, amp, end;
    } B[] = {{"CPU", "65\xC2\xB0", "4.5 GHz, 93 W", 71, 7, 62 * .95f, 46 * .95f, 71 * .95f},
             {"GPU", "74\xC2\xB0", "11.1 of 16 GB", 89, 31, 82, 26, 89},
             {"Memory", "32 GB", "16.9 GB free", 47, 11, 46, 8, 47}};
    const style_ramp_t RAMPS[] = {STYLE_CPU, STYLE_GPU, STYLE_MEMORY};
    for (int i = 0; i < 3; i++) {
        add_block(rect(16 + i * 333, 60, i == 2 ? 318 : 319, 376), BLOCK_NORMAL, GRID_BLOCK_RADIUS);
    }
    add_block(layout_grid(true)->system_disks, BLOCK_NORMAL, GRID_BLOCK_RADIUS);
    add_block(layout_grid(true)->system_network, BLOCK_NORMAL, GRID_BLOCK_RADIUS);
    show_blocks();
    title_bar("System");
    for (int i = 0; i < 3; i++) {
        layout_rect_t at = blocks[i].at;
        live_t *l = add_live(at.x + 1, at.y + at.h - 151, at.w - 2, 150, true, true, RAMPS[i], B[i].seed, B[i].base, B[i].amp, B[i].end);
        text(at.x + 23, 101, STYLE_BODY, STYLE_TEXT, B[i].name);
        text_right(at.x + at.w - 23, 101, STYLE_BODY, STYLE_QUIET, B[i].aside);
        l->number = percent(at.x + 23, 201, STYLE_BIGGEST, B[i].value);
        text(at.x + 23, 245, STYLE_BODY, STYLE_TEXT, B[i].under);
        text(at.x + 23, 418, STYLE_LABEL, STYLE_TEXT, "Last minute");
    }
    text(1037, 98, STYLE_LABEL, STYLE_QUIET, "Disks used");
    text(1037, 149, STYLE_BODY, STYLE_TEXT, "C:");
    text_right(1241, 149, STYLE_BODY, STYLE_TEXT, "62%");
    lv_obj_set_pos(controls_bar(page, 204, 62, STYLE_CPU), 1037, 180);
    text(1037, 238, STYLE_BODY, STYLE_TEXT, "E:");
    text_right(1241, 238, STYLE_BODY, STYLE_WARNING, "94%");
    lv_obj_set_pos(controls_bar(page, 204, 94, (style_ramp_t){STYLE_WARNING, STYLE_WARNING}), 1037, 269);
    text(1037, 352, STYLE_LABEL, STYLE_QUIET, "MB/s");
    text_right(1241, 352, STYLE_LABEL, STYLE_QUIET, "Ping 12 ms");
    icon(1037, 390, ICON_DOWN, STYLE_ICON_24, STYLE_TEXT);
    text(1069, 410, STYLE_BODY, STYLE_TEXT, "2.4");
    icon(1174, 390, ICON_UPL, STYLE_ICON_24, STYLE_TEXT);
    text_right(1241, 410, STYLE_BODY, STYLE_TEXT, "0.3");
}

/* A made-up day: a walk from `from` to `to`. */
static void walk(float *out, int count, int seed, float from, float to, float amp)
{
    float at = 0, end = 0;
    for (int pass = 0; pass < 2; pass++) {   /* the first pass finds where the walk ends, the second leans it onto `to` */
        uint32_t a = (uint32_t)seed;
        at = 0;
        for (int i = 0; i < count; i++) {
            float share = (float)i / (float)(count - 1);
            out[i] = from + (to - from) * share + at - end * share;
            a = (a * 9301 + 49297) % 233280;
            at += i < count - 1 ? ((float)a / 233280.0f - .5f) * amp : 0;
        }
        end = at;
    }
}

static void spark(int x, int y, int w, int h, int seed, bool up, bool dim, int count)
{
    float values[DAY];
    walk(values, count, seed, 100, up ? 101 : 99, .5f);
    lv_color_t color = up ? STYLE_UP : STYLE_DOWN;
    chart_set(chart_create(page, x, y, w, h, CHART_SPARK),
              &(chart_data_t){.values = values, .count = (size_t)count, .base = 100, .filled = .86f, .color = {color, color}, .dim = dim});
}

static void price(layout_rect_t at, bool up, bool dim, int seed)
{
    float values[DAY];
    walk(values, DAY, seed, 100, up ? 101.4f : 98.8f, .6f);
    lv_color_t color = up ? STYLE_UP : STYLE_DOWN;
    chart_set(chart_create(page, at.x, at.y, at.w, at.h, CHART_PRICE),
              &(chart_data_t){.values = values, .count = DAY, .base = 100.6f, .filled = .863f, .open = .344f, .close = .75f,
                              .color = {color, color}, .dim = dim});
}

static void sheet_prices(void)
{
    add_block(layout_grid(true)->stocks_detail, BLOCK_NORMAL, GRID_BLOCK_RADIUS);
    add_block(rect(16, 344, 374, 92), BLOCK_NORMAL, GRID_BLOCK_RADIUS);
    blocks[1].dim = true;
    add_block(rect(404, 344, 374, 92), BLOCK_NORMAL, GRID_BLOCK_RADIUS);
    for (int i = 0; i < 8; i++) {
        add_block(rect(792 + i % 2 * 241, 60 + i / 2 * 97 - (i / 2 == 3 ? 1 : 0), 231, 86), i == 0 ? BLOCK_CHOSEN : i == 7 ? BLOCK_ADD : BLOCK_NORMAL,
                  GRID_TILE_RADIUS);
        blocks[block_count - 1].dim = i == 6;
    }
    show_blocks();
    title_bar("Stocks");
    lv_obj_t *old = state_view_old(page, "Updated 35 min ago");
    lv_obj_align(old, LV_ALIGN_TOP_MID, 0, 16);
    text(39, 95, STYLE_BODY, STYLE_TEXT, "AAPL");
    text_right(755, 95, STYLE_BODY, STYLE_QUIET, "After hours");
    text(39, 173, STYLE_VALUE, STYLE_TEXT, "229.71");
    text(293, 143, STYLE_TITLE, STYLE_UP, "+0.14%");
    text(293, 174, STYLE_BODY, STYLE_UP, "+0.33");
    price(rect(39, 191, 716, 104), true, false, 4711);
    text(39, 317, STYLE_LABEL, STYLE_QUIET, "4:00");
    text_right(755, 317, STYLE_LABEL, STYLE_QUIET, "20:00");
    price(rect(38, 358, 330, 64), true, true, 811);
    price(rect(426, 358, 330, 64), false, false, 1234);
    static const char *const NAMES[] = {"AAPL", "NVDA", "MSFT", "GOOG", "TSLA", "AMZN", "Old"};
    for (int i = 0; i < 7; i++) {
        layout_rect_t at = blocks[3 + i].at;
        bool up = i % 2 == 0, dim = i == 6;
        lv_color_t color = up ? STYLE_UP : STYLE_DOWN;
        text(at.x + 15, at.y + 33, STYLE_BODY, dim ? style_dim(STYLE_TEXT, STYLE_BACKGROUND) : STYLE_TEXT, NAMES[i]);
        spark(at.x + 138, at.y + 11, 78, 32, 977 + i * 131, up, dim, DAY);
        text(at.x + 15, at.y + 70, STYLE_LABEL, dim ? style_dim(STYLE_TEXT, STYLE_BACKGROUND) : STYLE_TEXT, "229.71");
        text_right(at.x + 216, at.y + 70, STYLE_LABEL, dim ? style_dim(color, STYLE_BACKGROUND) : color, up ? "+0.14%" : "-0.30%");
    }
    lv_obj_t *add = text(1167, 407, STYLE_BODY, STYLE_QUIET, "Add stock");
    text_place(add, 1148, 407, LV_TEXT_ALIGN_CENTER);
}

static lv_obj_t *ring(int x, int y, int size, int share, style_ramp_t color, bool dim)
{
    lv_obj_t *obj = ring_create(page, x, y, size);
    ring_set(obj, (float)share / 100, color, dim);
    return obj;
}

static lv_obj_t *ring_text(lv_obj_t *on, style_text_t style, const char *words)
{
    lv_obj_t *label = text_create(on, style, STYLE_TEXT, words);
    lv_obj_center(label);
    return label;
}

static void sheet_rings(void)
{
    turning = 2;
    turning_looks[0] = BLOCK_NORMAL;
    turning_looks[1] = BLOCK_LIT;
    add_block(GRID_HOME_NOW, BLOCK_NORMAL, GRID_BLOCK_RADIUS);
    add_block(GRID_HOME_TOP_ROW, BLOCK_WARNING, GRID_BLOCK_RADIUS);
    add_block(GRID_HOME_BOTTOM_ROW, BLOCK_LIT, GRID_BLOCK_RADIUS);
    show_blocks();
    /* the lit row of a print that is nearly done, and the warning row of a hot PC */
    live_ring = ring(539, 286, 130, 96, STYLE_PRINT, false);
    live_percent = ring_text(live_ring, STYLE_TITLE, "96%");
    ring_percent = 96;
    text(703, 300, STYLE_BODY, STYLE_TEXT, "benchy_demo");
    text(703, 377, STYLE_VALUE, STYLE_TEXT, "4 min left");
    text(703, 417, STYLE_BODY, STYLE_TEXT, "Done at 17:52");
    text(541, 61, STYLE_TITLE, STYLE_TEXT, "GPU is too hot");
    text(541, 169, STYLE_BIGGEST, STYLE_WARNING, "91\xC2\xB0");
    text(541, 223, STYLE_BODY, STYLE_QUIET_LIT, "Limit 85\xC2\xB0");
    add_live(767, 139, 241, 112, false, false, STYLE_CPU, 7, 62, 46, 71);
    text(789, 55, STYLE_BODY, STYLE_TEXT, "CPU");
    text_right(988, 55, STYLE_BODY, STYLE_QUIET_LIT, "65\xC2\xB0");
    live[0].number = percent(786, 134, STYLE_VALUE, 71);
    add_live(1022, 139, 241, 112, false, true, STYLE_HOT, 31, 82, 26, 89);
    text(1044, 55, STYLE_BODY, STYLE_TEXT, "GPU");
    text_right(1243, 55, STYLE_BODY, STYLE_WARNING, "91\xC2\xB0");
    live[1].number = percent(1041, 134, STYLE_VALUE, 99);
    /* every size and colour, empty, full and old */
    ring_text(ring(36, 28, 186, 42, STYLE_PRINT, false), STYLE_SHORT, "42%");
    ring_text(ring(36, 230, 186, 48, STYLE_HOT, false), STYLE_SHORT, "48%");
    lv_obj_t *clock = ring(366, 33, 120, 72, STYLE_FOCUS, false);
    lv_obj_center(icon_create(clock, ICON_CLOCK, STYLE_ICON_36, STYLE_TEXT));
    ring_text(ring(228, 230, 120, 0, STYLE_PRINT, false), STYLE_TITLE, "0%");
    ring_text(ring(362, 230, 120, 1, STYLE_CPU, false), STYLE_TITLE, "1%");
    lv_obj_t *done = ring(228, 28, 130, 100, STYLE_FOCUS_UP, false);
    lv_obj_center(icon_create(done, ICON_CHECK, STYLE_ICON_72, STYLE_TEXT));
    ring(304, 352, 80, 42, STYLE_PRINT, true);
}

static void sheet_weather(void)
{
    static const struct {
        weather_glyph_t kind;
        block_look_t    look;
    } B[] = {{WEATHER_GLYPH_CLEAR_DAY, BLOCK_SUN},     {WEATHER_GLYPH_PARTLY_DAY, BLOCK_SUN},  {WEATHER_GLYPH_OVERCAST, BLOCK_SNOW},
             {WEATHER_GLYPH_FOG, BLOCK_SNOW},          {WEATHER_GLYPH_DRIZZLE, BLOCK_RAIN},    {WEATHER_GLYPH_RAIN, BLOCK_RAIN},
             {WEATHER_GLYPH_STORM, BLOCK_RAIN},        {WEATHER_GLYPH_SNOW, BLOCK_SNOW},       {WEATHER_GLYPH_SLEET, BLOCK_RAIN},
             {WEATHER_GLYPH_CLEAR_NIGHT, BLOCK_NIGHT}, {WEATHER_GLYPH_PARTLY_NIGHT, BLOCK_NIGHT}, {WEATHER_GLYPH_SNOW, BLOCK_SNOW}};
    turning = 0;
    turning_looks[0] = BLOCK_NIGHT;
    turning_looks[1] = BLOCK_SUN;
    for (int i = 0; i < 12; i++) {
        add_block(rect(16 + i % 6 * 210, 16 + i / 6 * 160, i % 6 == 5 ? 198 : 196, 146), B[i].look, GRID_BLOCK_RADIUS);
    }
    for (int i = 0; i < 11; i++) {
        add_block(rect(16 + i * 114, 336, i == 10 ? 108 : 104, 100), i == 0 ? BLOCK_CHOSEN : BLOCK_NORMAL, GRID_TILE_RADIUS);
    }
    show_blocks();
    for (int i = 0; i < 12; i++) {
        layout_rect_t at = blocks[i].at;
        weather_picture_set(weather_picture_create(page, at.x + 34, at.y + 9, WEATHER_PICTURE, WEATHER_ALIGN_CENTER), B[i].kind, i == 11);
    }
    text(1088, 312, STYLE_LABEL, STYLE_QUIET_WEATHER, "Old data");
    for (int i = 0; i < 11; i++) {
        layout_rect_t at = blocks[12 + i].at;
        int px = i < 6 ? 80 : 48;
        weather_still_set(weather_still_create(page, at.x + (at.w - px) / 2, at.y + (at.h - px) / 2, px), B[i].kind, false);
    }
}

static void sheet_controls(void)
{
    add_block(GRID_SETTINGS_NAMES, BLOCK_NORMAL, GRID_BLOCK_RADIUS);
    add_block(GRID_SETTINGS_CONTROLS, BLOCK_NORMAL, GRID_BLOCK_RADIUS);
    show_blocks();
    title_bar("Settings");
    static const struct {
        icon_t      icon;
        const char *name;
    } NAMES[] = {{ICON_WIFI, "Wi-Fi"}, {ICON_SUNUV, "Display"}, {ICON_PIN, "Time and place"}, {ICON_TEMP, "Units"}, {ICON_HOME, "Home"}};
    for (int i = 0; i < 5; i++) {
        lv_obj_t *row = controls_list_row(page, 278, GRID_SETTINGS_NAME_H, NAMES[i].icon, NAMES[i].name);
        lv_obj_set_pos(row, 27, 69 + i * GRID_SETTINGS_NAME_H);
        controls_list_row_set_chosen(row, i == 1);
    }
    lv_obj_t *row = controls_row(page, 886, "Brightness", nullptr);
    lv_obj_set_pos(row, 353, 78);
    lv_obj_t *slot = controls_row_slot(row);
    controls_slider(slot, 360, 44, 5, 70);
    text_create(slot, STYLE_BODY, STYLE_TEXT, "70%");
    row = controls_row(page, 886, "Sleep when not touched", nullptr);
    lv_obj_set_pos(row, 353, 78 + 68);
    controls_choice(controls_row_slot(row), (const char *const[]){"Never", "5 min", "15 min", "30 min"}, 4, 0);
    row = controls_row(page, 886, "Turn off every night", nullptr);
    lv_obj_set_pos(row, 353, 78 + 136);
    controls_button(controls_row_slot(row), CONTROLS_NORMAL, CONTROLS_NO_ICON, "00:00 to 06:00");
    controls_switch(controls_row_slot(row), false);
    row = controls_row(page, 886, "Bedside clock", "Tap the row or the switch");
    lv_obj_set_pos(row, 353, 78 + 204);
    controls_button(controls_row_slot(row), CONTROLS_NORMAL, CONTROLS_NO_ICON, "22:30 to 07:00");
    controls_switch(controls_row_slot(row), true);
    row = controls_row(page, 886, "A network with a very long name that cannot fit in here", "Connected, 192.168.1.42");
    lv_obj_set_pos(row, 353, 78 + 272);
    controls_button(controls_row_slot(row), CONTROLS_NORMAL, ICON_RELOAD, "Scan");
    controls_button(controls_row_slot(row), CONTROLS_DANGER, CONTROLS_NO_ICON, "Forget");
    controls_button(controls_row_slot(row), CONTROLS_NORMAL, ICON_UPL, nullptr);
}

static void sheet_menu(void)
{
    add_block(GRID_MENU, BLOCK_MENU, GRID_BLOCK_RADIUS);
    add_block(rect(35, 121, 580, 164), BLOCK_MENU_FOCUS, GRID_TILE_RADIUS);
    add_block(rect(629, 121, 301, 164), BLOCK_MENU_TILE, GRID_TILE_RADIUS);
    add_block(rect(944, 121, 301, 164), BLOCK_MENU_TILE, GRID_TILE_RADIUS);
    add_block(rect(16, 318, 580, 118), BLOCK_MENU_TILE, GRID_TILE_RADIUS);
    show_blocks();
    icon(41, 51, ICON_SUNUV, STYLE_ICON_36, STYLE_TEXT);
    lv_obj_set_pos(controls_slider(page, 942, 56, 5, 70), 95, 41);
    text(1061, 80, STYLE_TITLE, STYLE_TEXT, "70%");
    lv_obj_set_pos(controls_button(page, CONTROLS_ROUND, ICON_GEAR, nullptr), 1169, 31);
    text(55, 159, STYLE_BODY, STYLE_TEXT, "Focus");
    text_right(595, 159, STYLE_BODY, STYLE_QUIET_WEATHER, "Ends at 18:06");
    text(55, 257, STYLE_VALUE, STYLE_TEXT, "18:00");
    static const icon_t SIGNS[] = {ICON_PAUSE, ICON_STOP};
    for (int i = 0; i < 2; i++) {
        lv_obj_t *button = controls_button(page, CONTROLS_MENU_FOCUS, SIGNS[i], nullptr);
        lv_obj_set_width(button, 96);
        lv_obj_set_pos(button, 389 + i * 110, 195);
    }
    icon(649, 137, ICON_SCREENOFF, STYLE_ICON_36, STYLE_TEXT);
    text(649, 234, STYLE_TITLE, STYLE_TEXT, "Screen off");
    text(649, 264, STYLE_LABEL, STYLE_QUIET, "Touch to wake");
    icon(964, 137, ICON_WIFI, STYLE_ICON_36, STYLE_WARNING);
    text(964, 234, STYLE_TITLE, STYLE_WARNING, "No Wi-Fi");
    text(964, 264, STYLE_LABEL, STYLE_QUIET, "Open Wi-Fi settings");
    static const char *const MINUTES[] = {"15", "25", "45", "60"};
    for (int i = 0; i < 4; i++) {
        lv_obj_t *button = controls_button(page, CONTROLS_MENU, CONTROLS_NO_ICON, MINUTES[i]);
        lv_obj_set_width(button, 127);
        lv_obj_set_pos(button, 36 + i * 137, 341);
    }
    lv_obj_t *resume = controls_button(page, CONTROLS_MENU, ICON_RESUME, nullptr);
    lv_obj_set_width(resume, 96);
    lv_obj_set_pos(resume, 629, 341);
    lv_obj_set_pos(controls_button(page, CONTROLS_MAIN, CONTROLS_NO_ICON, "Main action"), 760, 341);
}

static void sheet_loading(void)
{
    add_block(GRID_HOME_NOW, BLOCK_UNKNOWN, GRID_BLOCK_RADIUS);
    blocks[block_count++] = state_view_shape(43, 290, 150, 66, true);
    blocks[block_count++] = state_view_shape(43, 370, 210, 30, true);
    blocks[block_count++] = state_view_shape(361, 289, 112, 112, true);
    add_block(rect(516, 16, 440, 236), BLOCK_NORMAL, GRID_BLOCK_RADIUS);
    add_block(rect(970, 16, 294, 236), BLOCK_NORMAL, GRID_BLOCK_RADIUS);
    add_block(GRID_HOME_BOTTOM_ROW, BLOCK_NORMAL, GRID_BLOCK_RADIUS);
    for (int i = 0; i < 4; i++) {
        int middle = 584 + i * 101 + (i > 1 ? 1 : 0);
        blocks[block_count++] = state_view_shape(middle - 28, 35, 56, 22, false);
        blocks[block_count++] = state_view_shape(middle - 35, 101, 70, 64, false);
        blocks[block_count++] = state_view_shape(middle - 38, 209, 76, 24, false);
    }
    blocks[block_count++] = state_view_shape(539, 289, 124, 124, false);
    blocks[block_count++] = state_view_shape(687, 292, 180, 22, false);
    blocks[block_count++] = state_view_shape(687, 328, 300, 46, false);
    blocks[block_count++] = state_view_shape(687, 388, 230, 22, false);
    show_blocks();
    text(34, 174, STYLE_CLOCK, STYLE_TEXT, "17:48");
    text(43, 233, STYLE_TITLE, STYLE_TEXT, "Tuesday 22 December");
    static const char *const NAMES[] = {"AAPL", "NVDA", "MSFT", "GOOG"};
    for (int i = 0; i < 4; i++) {
        text(991, 55 + i * 58 - (i > 1 ? 1 : 0), STYLE_BODY, STYLE_TEXT, NAMES[i]);
        text_right(1243, 55 + i * 58 - (i > 1 ? 1 : 0), STYLE_BODY, STYLE_QUIET, "--");
    }
}

/* The weather block of Home, with new data and with old: the picture on its coloured block, the clock stays bright. */
static void now_block(int x, bool old)
{
    lv_color_t ground = lv_color_hex(0x2C3850);   /* what the shading is near the words */
    lv_color_t words = old ? style_dim(STYLE_TEXT, ground) : STYLE_TEXT;
    text(x + 18, 174, STYLE_CLOCK, STYLE_TEXT, "17:48");
    text(x + 27, 233, STYLE_TITLE, STYLE_TEXT, old ? "Tuesday 22 Dec" : "Tuesday 22 December");
    text(x + 21, 346, STYLE_BIGGEST, words, "-2\xC2\xB0");
    text(x + 167, 297, STYLE_BODY, old ? style_dim(STYLE_QUIET_WEATHER, ground) : STYLE_QUIET_WEATHER, "Feels");
    text(x + 167, 344, STYLE_LARGE, words, "-8\xC2\xB0");
    text(x + 27, 399, STYLE_TITLE, words, "Snow until 22:00");
    weather_picture_set(weather_picture_create(page, x + 333, 287, WEATHER_PICTURE, WEATHER_ALIGN_RIGHT), WEATHER_GLYPH_SNOW, old);
    if (old) {
        lv_obj_align(state_view_old(page, "No Wi-Fi, 35 min"), LV_ALIGN_TOP_RIGHT, x + 486 - 25 - LAYOUT_SCREEN_W, 207);
    }
}

static void sheet_old(void)
{
    add_block(GRID_HOME_NOW, BLOCK_SNOW, GRID_BLOCK_RADIUS);
    add_block(rect(516, 16, 486, 420), BLOCK_SNOW, GRID_BLOCK_RADIUS);
    add_block(rect(1016, 16, 248, 203), BLOCK_NORMAL, GRID_BLOCK_RADIUS);
    add_block(rect(1016, 233, 248, 203), BLOCK_NORMAL, GRID_BLOCK_RADIUS);
    blocks[2].dim = true;
    show_blocks();
    now_block(16, false);
    now_block(516, true);
    for (int i = 0; i < 2; i++) {
        bool dim = i == 0;
        lv_color_t words = dim ? style_dim(STYLE_TEXT, STYLE_BACKGROUND) : STYLE_TEXT;
        float values[VALUES];
        sample(values, VALUES, 7, 62, 46, 71);
        lv_obj_t *chart = chart_create(page, 1017, 106 + i * 217, 246, 112, CHART_GLOW);
        chart_clip(chart, GRID_BLOCK_RADIUS - 1, GRID_BLOCK_RADIUS - 1);
        chart_set(chart, &(chart_data_t){.values = values, .count = VALUES, .low = 0, .high = 100, .base = NAN, .color = STYLE_CPU, .dim = dim});
        text(1038, 55 + i * 217, STYLE_BODY, words, dim ? "Old data" : "New data");
        text(1036, 122 + i * 217, STYLE_LARGE, words, "71%");
    }
}

static void clicked(lv_event_t *e)
{
    controls_button_set_text(lv_event_get_current_target_obj(e), "Tapped");
}

static void sheet_message(void)
{
    static const struct {
        const char *sentence, *hint, *button;
        int         icon;
    } M[] = {{"Add your printer", "Sign in once with your phone. Bambu Lab printers only.", "Set up printer", -1},
             {"PC is not connected", "This page fills in by itself when your PC is on and the app is running.", nullptr, ICON_PC}};
    for (int i = 0; i < 2; i++) {
        add_block(rect(16, 16 + i * 145, 1248, 131), BLOCK_NORMAL, GRID_BLOCK_RADIUS);
    }
    add_block(rect(16, 306, 1248, 130), BLOCK_NORMAL, GRID_BLOCK_RADIUS);
    show_blocks();
    for (int i = 0; i < 2; i++) {
        state_view_message(page, &(state_view_message_t){.at = blocks[i].at, .sentence = M[i].sentence, .hint = M[i].hint,
                                                         .button = M[i].button, .icon = M[i].icon, .on_click = clicked});
    }
    state_view_nothing(page, blocks[2].at, "No planes nearby", "Nothing in the air within 50 nm");
}

static void sheet_bedside(void)
{
    lv_obj_t *black = lv_obj_create(page);
    lv_obj_remove_style_all(black);
    lv_obj_set_size(black, LAYOUT_SCREEN_W, LAYOUT_SCREEN_H);
    lv_obj_set_style_bg_color(black, STYLE_BEDSIDE_BACK, 0);
    lv_obj_set_style_bg_opa(black, LV_OPA_COVER, 0);
    lv_obj_set_clickable(black, false);
    text_place(text_create(page, STYLE_BEDSIDE, STYLE_BEDSIDE_CLOCK, "23:40"), 640, 291, LV_TEXT_ALIGN_CENTER);
    text_place(text_create(page, STYLE_TITLE, STYLE_BEDSIDE_DATE, "Tuesday 22 December"), 640, 385, LV_TEXT_ALIGN_CENTER);
}

static const struct {
    const char *name;
    void      (*build)(void);
} SHEETS[PARTS_SHEETS] = {
    {"blocks", sheet_blocks},     {"text", sheet_text},         {"icons, 24 and 36 px", sheet_icons},
    {"icons, 72 px", sheet_icons_large}, {"charts", sheet_charts}, {"price charts", sheet_prices},
    {"rings and lit rows", sheet_rings}, {"weather pictures", sheet_weather}, {"controls", sheet_controls},
    {"menu controls", sheet_menu}, {"loading", sheet_loading},  {"old data", sheet_old},
    {"messages", sheet_message},  {"bedside clock", sheet_bedside},
};

void parts_screen_show(int sheet)
{
    lv_obj_t *screen = lv_screen_active();
    lv_obj_clean(screen);
    lv_obj_set_scrollable(screen, false);
    block_count = 0;
    live_count = 0;
    live_ring = nullptr;
    turning = -1;
    page = block_page_create(screen);
    SHEETS[sheet].build();
}

const char *parts_screen_name(int sheet)
{
    return SHEETS[sheet].name;
}

void parts_screen_tick(void)
{
    for (int i = 0; i < live_count; i++) {
        live_t *l = &live[i];
        float first = l->values[0];
        for (int k = 0; k + 1 < VALUES; k++) {
            l->values[k] = l->values[k + 1];
        }
        l->values[VALUES - 1] = first;
        show_live(l);
        if (l->number != nullptr) {
            char words[8];
            snprintf(words, sizeof words, "%d", LV_CLAMP(10, (int)first, 99));
            text_set(l->number, words);
        }
    }
    if (turning >= 0) {
        blocks[turning].look = turning_looks[blocks[turning].look == turning_looks[0]];
        show_blocks();
    }
    if (live_ring != nullptr) {
        char words[8];
        ring_percent = ring_percent >= 100 ? 90 : ring_percent + 1;
        snprintf(words, sizeof words, "%d%%", ring_percent);
        ring_set(live_ring, (float)ring_percent / 100, STYLE_PRINT, false);
        text_set(live_percent, words);
    }
}
