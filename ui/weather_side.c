/* The Weather page's three instruments: the wind with its dial, the sun with its arc, the air and the UV index. */
#include "weather_blocks.h"

#include "clockfmt.h"
#include "overlay.h"
#include "text.h"

#include <stdio.h>

/* All three blocks: a quiet name, a value and a quiet line, measured from the block's top left corner. */
constexpr int WORDS_X = 19;
constexpr int UNIT_GAP = 7;

/* The instruments, from the block's right side and top. */
constexpr int DIAL = 76;
constexpr int ARC_W = 84;
constexpr int ARC_H = 60;

/* The air block has a value with a small coloured bar twice. */
constexpr int AIR_BAR_W = 44;
constexpr int AIR_BAR_H = 6;
constexpr int AIR_UV_X = 167;

/* The heights in the three blocks, which are higher without the title bar (layout.h). */
typedef struct {
    int16_t name, value, line;
    int16_t dial, arc;
    int16_t air_name, air_value, air_bar;
} heights_t;

static const heights_t HEIGHTS[2] = {
    [true] = {35, 68, 96, 20, 28, 38, 77, 92},
    [false] = {42, 75, 103, 27, 35, 45, 84, 99},
};

typedef struct {
    overlay_t over;                /* first: overlay.h frees the whole */
    bool      old, drawn;
    int       from;                /* the dial: degrees, -1 when missing */
    weather_sun_state_t state;     /* the arc */
    float     share;
} instrument_t;

static struct {
    bool          old, bar;
    instrument_t *dial, *arc;      /* nullptr when memory ran out */
    lv_obj_t     *wind, *unit, *from, *sun_name, *sun, *sun_line;
    struct {
        lv_obj_t *value, *bar;
    } air, uv;
} sd;

layout_rect_t weather_side_place(int index, bool bar)
{
    layout_rect_t at = layout_grid(bar)->weather_side;
    at.y = (int16_t)(at.y + index * (at.h + layout_grid(bar)->weather_side_gap));
    return at;
}

/* ---- the dial ---- */

/* The arrow points where the wind blows to: down on the dial for a wind from the north. `x`, `y` from the middle. */
static bool in_arrow(float x, float y, float c, float s)
{
    static const float ARROW[][2] = {{0, 22}, {-11, -14}, {0, -7}, {11, -14}};
    constexpr int N = sizeof ARROW / sizeof ARROW[0];
    float ax = x * c + y * s, ay = y * c - x * s;
    bool  in = false;
    for (int i = 0, j = N - 1; i < N; j = i++) {
        if ((ARROW[i][1] > ay) != (ARROW[j][1] > ay) &&
            ax < (ARROW[j][0] - ARROW[i][0]) * (ay - ARROW[i][1]) / (ARROW[j][1] - ARROW[i][1]) + ARROW[i][0]) {
            in = !in;
        }
    }
    return in;
}

static void draw_dial(instrument_t *in)
{
    constexpr float RING = 35;
    constexpr float RING_W = 4;
    constexpr float TICK = 8;
    constexpr float TICK_W = 3;
    constexpr int   FINE = 4;   /* the arrow's edges are measured at 4 x 4 points in a pixel */
    float turn = (float)in->from * (float)M_PI / 180, c = cosf(turn), s = sinf(turn);
    overlay_begin(&in->over);
    for (int y = 0; y < DIAL; y++) {
        for (int x = 0; x < DIAL; x++) {
            uint8_t *p = in->over.pixels + (y * DIAL + x) * 3;
            float px = (float)x + .5f - DIAL / 2.0f, py = (float)y + .5f - DIAL / 2.0f;
            overlay_mix(p, weather_ink(STYLE_RADAR_RING, in->old), overlay_cover(fabsf(hypotf(px, py) - RING) - RING_W / 2));
            float along = LV_MAX(fabsf(px), fabsf(py)), side = LV_MIN(fabsf(px), fabsf(py));
            float tick = overlay_cover(side - TICK_W / 2) * overlay_cover(fabsf(along - (RING - TICK / 2)) - TICK / 2);
            overlay_mix(p, weather_ink(STYLE_QUIET, in->old), tick);
            int hits = 0;
            for (int i = 0; in->from >= 0 && i < FINE * FINE; i++) {
                hits += in_arrow(px + ((float)(i % FINE) + .5f) / FINE - .5f, py + ((float)(i / FINE) + .5f) / FINE - .5f, c, s);
            }
            overlay_mix(p, weather_ink(STYLE_RAIN, in->old), (float)hits / (FINE * FINE));
        }
    }
    overlay_end(&in->over);
}

/* ---- the arc ---- */

constexpr float ARC_X = 42;
constexpr float ARC_BASE = 46;
constexpr float ARC_R = 34;
constexpr float ARC_LINE = 5;

/* From a point to the arc that runs from its left end to the angle `end`. */
static float arc_distance(float x, float y, float end)
{
    float dx = x - ARC_X, dy = ARC_BASE - y, angle = atan2f(dy, dx);
    if (angle >= end) {
        return fabsf(hypotf(dx, dy) - ARC_R) - ARC_LINE / 2;
    }
    float left = hypotf(dx + ARC_R, dy), right = hypotf(dx - ARC_R * cosf(end), dy - ARC_R * sinf(end));
    return LV_MIN(left, right) - ARC_LINE / 2;
}

static void draw_arc(instrument_t *in)
{
    constexpr float SUN = 8;
    constexpr float HORIZON_X = .5f;
    constexpr float HORIZON_Y = 53.5f;
    constexpr float HORIZON_W = 83;
    constexpr float HORIZON_H = 3;
    constexpr float MOON_Y = 38;
    constexpr float MOON = 9;
    constexpr float SHADE_X = 46;
    constexpr float SHADE_Y = 35;
    constexpr float SHADE = 8;
    bool  up = in->state == WEATHER_SUN_SETS;
    float at = (float)M_PI * (1 - in->share), sx = ARC_X + ARC_R * cosf(at), sy = ARC_BASE - ARC_R * sinf(at);
    overlay_begin(&in->over);
    for (int y = 0; y < ARC_H; y++) {
        for (int x = 0; x < ARC_W; x++) {
            uint8_t *p = in->over.pixels + (y * ARC_W + x) * 3;
            float px = (float)x + .5f, py = (float)y + .5f;
            overlay_mix(p, weather_ink(STYLE_RADAR_RING, in->old), overlay_cover(arc_distance(px, py, 0)));
            float ground = overlay_box_distance(px - HORIZON_X, py - HORIZON_Y, HORIZON_W, HORIZON_H, HORIZON_H / 2);
            overlay_mix(p, weather_ink(STYLE_RADAR_EDGE, in->old), overlay_cover(ground));
            if (up) {
                float d = LV_MIN(arc_distance(px, py, at), hypotf(px - sx, py - sy) - SUN);
                overlay_mix(p, weather_ink(STYLE_SUN, in->old), overlay_cover(d));
            } else if (in->state != WEATHER_SUN_UNKNOWN) {
                float moon = overlay_cover(hypotf(px - ARC_X, py - MOON_Y) - MOON);
                overlay_mix(p, weather_ink(STYLE_MOON, in->old), moon * (1 - overlay_cover(hypotf(px - SHADE_X, py - SHADE_Y) - SHADE)));
            }
        }
    }
    overlay_end(&in->over);
}

static void redraw_cb(lv_event_t *e)
{
    instrument_t *in = lv_event_get_user_data(e);
    if (in->drawn) {
        (in == sd.dial ? draw_dial : draw_arc)(in);
    }
}

static instrument_t *instrument(lv_obj_t *page, int x, int y, int w, int h, bool old)
{
    instrument_t *in = lv_malloc_zeroed(sizeof *in);
    if (in != nullptr && !overlay_init(&in->over, page, x, y, w, h, redraw_cb)) {
        lv_free(in);
        return nullptr;
    }
    if (in != nullptr) {
        in->old = old;
    }
    return in;
}

/* ---- the blocks ---- */

static lv_obj_t *words(lv_obj_t *page, layout_rect_t at, int x, int baseline, style_text_t style, lv_color_t color)
{
    return text_at(page, at.x + x, at.y + baseline, LV_TEXT_ALIGN_LEFT, style, weather_ink(color, sd.old));
}

static lv_obj_t *bar(lv_obj_t *page, layout_rect_t at, int x)
{
    lv_obj_t *obj = lv_obj_create(page);
    lv_obj_remove_style_all(obj);
    lv_obj_set_clickable(obj, false);
    lv_obj_set_pos(obj, at.x + x, at.y + HEIGHTS[sd.bar].air_bar);
    lv_obj_set_size(obj, AIR_BAR_W, AIR_BAR_H);
    lv_obj_set_style_radius(obj, AIR_BAR_H / 2, 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    return obj;
}

void weather_side_build(lv_obj_t *page, bool old, bool bar_over)
{
    sd.old = old;
    sd.bar = bar_over;
    const heights_t *y = &HEIGHTS[bar_over];
    layout_rect_t at = weather_side_place(0, bar_over);
    int right = at.x + at.w - WORDS_X;
    text_set(words(page, at, WORDS_X, y->name, STYLE_LABEL, STYLE_QUIET), "Wind");
    sd.wind = words(page, at, WORDS_X, y->value, STYLE_TITLE, STYLE_TEXT);
    sd.unit = words(page, at, WORDS_X, y->value, STYLE_LABEL, STYLE_TEXT);
    sd.from = words(page, at, WORDS_X, y->line, STYLE_LABEL, STYLE_QUIET);
    sd.dial = instrument(page, right - DIAL, at.y + y->dial, DIAL, DIAL, old);

    at = weather_side_place(1, bar_over);
    sd.sun_name = words(page, at, WORDS_X, y->name, STYLE_LABEL, STYLE_QUIET);
    sd.sun = words(page, at, WORDS_X, y->value, STYLE_TITLE, STYLE_TEXT);
    sd.sun_line = words(page, at, WORDS_X, y->line, STYLE_LABEL, STYLE_QUIET);
    sd.arc = instrument(page, right - ARC_W, at.y + y->arc, ARC_W, ARC_H, old);

    at = weather_side_place(2, bar_over);
    text_set(words(page, at, WORDS_X, y->air_name, STYLE_LABEL, STYLE_QUIET), "Air quality");
    text_set(words(page, at, AIR_UV_X, y->air_name, STYLE_LABEL, STYLE_QUIET), "UV");
    sd.air.value = words(page, at, WORDS_X, y->air_value, STYLE_TITLE, STYLE_TEXT);
    sd.uv.value = words(page, at, AIR_UV_X, y->air_value, STYLE_TITLE, STYLE_TEXT);
    sd.air.bar = bar(page, at, WORDS_X);
    sd.uv.bar = bar(page, at, AIR_UV_X);
}

static void refresh_wind(const weather_rec_t *w, bool mph)
{
    char value[16] = "--", line[16] = "";
    if (w->wind.valid) {
        snprintf(value, sizeof value, "%d", weather_speed(w->wind.v, mph));
    }
    if (w->wind_from.valid) {
        snprintf(line, sizeof line, "From %s", weather_compass(w->wind_from.v));
    }
    text_set(sd.wind, value);
    text_set(sd.unit, !w->wind.valid ? "" : mph ? "mph" : "km/h");
    lv_obj_set_x(sd.unit, layout_grid(sd.bar)->weather_side.x + WORDS_X + text_width(STYLE_TITLE, value) + UNIT_GAP);
    text_set(sd.from, line);
    int from = w->wind_from.valid ? w->wind_from.v : -1;
    if (sd.dial != nullptr && (!sd.dial->drawn || sd.dial->from != from)) {
        sd.dial->from = from;
        sd.dial->drawn = true;
        draw_dial(sd.dial);
    }
}

static void refresh_sun(const weather_sun_t *sun, bool use24)
{
    char time[16] = "--", rose[16], line[24] = "";
    bool rises = sun->state == WEATHER_SUN_RISES_TODAY || sun->state == WEATHER_SUN_RISES_TOMORROW;
    /* The name says whether it is morning or evening, so AM and PM are left out: there is no room beside the arc. */
    if (sun->minute.valid) {
        clockfmt_time(time, sizeof time, nullptr, 0, sun->minute.v / 60, sun->minute.v % 60, use24);
    }
    if (sun->state == WEATHER_SUN_SETS) {
        clockfmt_time(rose, sizeof rose, nullptr, 0, sun->rose.v / 60, sun->rose.v % 60, use24);
        snprintf(line, sizeof line, "Rose %s", rose);
    } else if (rises && sun->minute.valid) {
        snprintf(line, sizeof line, sun->state == WEATHER_SUN_RISES_TODAY ? "Today" : "Tomorrow");
    }
    text_set(sd.sun_name, rises ? "Sunrise" : "Sunset");
    text_set(sd.sun, time);
    text_set(sd.sun_line, line);
    if (sd.arc != nullptr && (!sd.arc->drawn || sd.arc->state != sun->state || sd.arc->share != sun->share)) {
        sd.arc->state = sun->state;
        sd.arc->share = sun->share;
        sd.arc->drawn = true;
        draw_arc(sd.arc);
    }
}

static void refresh_value(lv_obj_t *label, lv_obj_t *bar, opt_i16_t value, lv_color_t color)
{
    char words[8] = "--";
    if (value.valid) {
        snprintf(words, sizeof words, "%d", value.v);
    }
    text_set(label, words);
    lv_obj_set_hidden(bar, !value.valid);
    color = weather_ink(color, sd.old);
    if (!lv_color_eq(lv_obj_get_style_bg_color(bar, 0), color)) {
        lv_obj_set_style_bg_color(bar, color, 0);
    }
}

void weather_side_refresh(const weather_rec_t *w, const weather_sun_t *sun, bool mph, bool use24)
{
    refresh_wind(w, mph);
    refresh_sun(sun, use24);
    weather_aqi_band_t air = weather_aqi_band(w->aqi.v);
    refresh_value(sd.air.value, sd.air.bar, w->aqi,
                  air == WEATHER_AQI_GOOD ? STYLE_UP : air == WEATHER_AQI_MODERATE ? STYLE_WARNING : STYLE_FAILED);
    weather_uv_band_t uv = weather_uv_band(w->uv.v);
    refresh_value(sd.uv.value, sd.uv.bar, w->uv,
                  uv == WEATHER_UV_LOW ? STYLE_UP : uv == WEATHER_UV_MODERATE ? STYLE_WARNING : STYLE_FAILED);
}
