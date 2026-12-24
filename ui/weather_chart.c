/* The Weather page's chart: 24 hours of temperature over bars for the chance of rain, composed into one solid picture
 * together with the shade of the night and the small weather pictures. */
#include "weather_blocks.h"

#include "overlay.h"
#include "text.h"
#include "weather/weather_draw.h"
#include "weather_picture.h"

#include <stdio.h>
#include <string.h>

/* The picture lies between the words over the chart and the times under it, inside the block's edge. All that follows is
 * measured from its top left corner. */
constexpr int TOP = 47;
constexpr int W = 690 - 2;                /* the block is as wide with the title bar as without */
constexpr float HOUR_X = 38;          /* the middle of the first hour */
constexpr float HOUR_W = 26.7f;
constexpr float LINE_TOP = 66;        /* the line keeps between these two */
constexpr float COLOR_TOP = 62;       /* and takes its colour from its height, between here and the bottom */
constexpr float LINE_SPAN = 4;        /* degrees C: a day that changes less stays flatter */
constexpr float LINE_WIDTH = 5;
constexpr float OUTLINE_WIDTH = 9;
constexpr float BAR_W = 20;
constexpr float BAR_RADIUS = 5;
constexpr float DOT = 9.5f;
constexpr float DOT_INSIDE = 6.5f;
#define NIGHT_OPA   .5f
#define FILL_OPA    .22f
#define BAR_OPA     .8f
#define OUTLINE_OPA .55f

constexpr int STEP = 4;               /* every fourth hour has words */
constexpr int MARKS = WEATHER_CHART_HOURS / STEP;
constexpr int PICTURE = WEATHER_STILL_SMALL;
constexpr int PICTURE_Y = 12;
constexpr int DEGREES_X = 26;         /* from the middle of the hour */
constexpr int DEGREES_Y = 85;         /* these are measured from the top of the block */
constexpr int TIME_X = -16;
constexpr int CHANCE_EDGE = 50;       /* its middle stays this far from the sides */

/* The block is higher without the title bar, and the chart with it. */
typedef struct {
    int16_t h;               /* of the picture */
    float   line_bottom;
    float   bar_scale;       /* pixels for a percent */
    int16_t time, chance;    /* baselines from the top of the block */
} heights_t;

static const heights_t HEIGHTS[2] = {
    [true] = {150, 124, .86f, 222, 186},
    [false] = {194, 160, 1.18f, 266, 230},
};

typedef struct {
    overlay_t       over;             /* first: overlay.h frees the whole */
    weather_chart_t data;
    bool            old, drawn;
    const heights_t *m;
    float           line[W];          /* the height of the line at each column; NAN: no line */
    uint8_t         scratch[];        /* for the small pictures, and what lies under one */
} hours_t;

static struct {
    bool      bar;
    hours_t  *hours;                  /* nullptr when memory ran out: the words still show */
    lv_obj_t *degrees[MARKS], *time[MARKS], *chance;
} ch;

static float hour_x(int hour)
{
    return HOUR_X + HOUR_W * (float)hour;
}

/* ---- the picture ---- */

static uint8_t *pixel(const overlay_t *o, int x, int y)
{
    return o->pixels + (y * o->w + x) * 3;
}

static void draw_nights(hours_t *h)
{
    lv_color_t shade = weather_ink(STYLE_CHART_NIGHT, h->old);
    const weather_chart_t *d = &h->data;
    for (int i = 0; i < d->count; i++) {
        if (!d->night[i]) {
            continue;
        }
        /* An hour's own strip; the first and the last one reach the sides of the block. */
        int from = i == 0 ? 0 : (int)(hour_x(i) - HOUR_W / 2 + .5f);
        int to = i == WEATHER_CHART_HOURS - 1 ? W : (int)(hour_x(i) + HOUR_W / 2 + .5f);
        for (int y = 0; y < h->over.h; y++) {
            for (int x = from; x < to; x++) {
                overlay_mix(pixel(&h->over, x, y), shade, NIGHT_OPA);
            }
        }
    }
}

static void draw_bar(hours_t *h, float left, float height)
{
    style_ramp_t color = h->old ? style_dim_ramp(STYLE_RAIN_BAR, STYLE_BACKGROUND) : STYLE_RAIN_BAR;
    float top = (float)h->over.h - height, r = LV_MIN(BAR_RADIUS, height / 2);
    for (int y = (int)top; y < h->over.h; y++) {
        lv_color_t c = overlay_ramp(color.from, color.to, ((float)y + .5f - top) / height);
        for (int x = (int)left; x < W && (float)x < left + BAR_W; x++) {
            float d = overlay_box_distance((float)x + .5f - left, (float)y + .5f - top, BAR_W, height, r);
            overlay_mix(pixel(&h->over, x, y), c, overlay_cover(d) * BAR_OPA);
        }
    }
}

/* The heights of the hours, then a smooth curve through them, as the mockup draws it. */
static void find_line(hours_t *h)
{
    const weather_chart_t *d = &h->data;
    float low = INFINITY, high = -INFINITY, y[WEATHER_CHART_HOURS];
    for (int i = 0; i < d->count; i++) {
        if (!isnan(d->temp[i])) {
            low = LV_MIN(low, d->temp[i]);
            high = LV_MAX(high, d->temp[i]);
        }
    }
    float scale = (h->m->line_bottom - LINE_TOP) / LV_MAX(high - low, LINE_SPAN);
    for (int i = 0; i < WEATHER_CHART_HOURS; i++) {
        y[i] = i < d->count ? h->m->line_bottom - (d->temp[i] - low) * scale : NAN;
    }
    for (int x = 0; x < W; x++) {
        float at = ((float)x + .5f - HOUR_X) / HOUR_W;
        int   i = (int)at;
        h->line[x] = NAN;
        if (at < 0 || i >= WEATHER_CHART_HOURS - 1 || isnan(y[i]) || isnan(y[i + 1])) {
            continue;
        }
        float a = y[i], b = y[i + 1], t = at - (float)i, u = 1 - t;
        float before = i > 0 && !isnan(y[i - 1]) ? y[i - 1] : a;
        float after = i + 2 < WEATHER_CHART_HOURS && !isnan(y[i + 2]) ? y[i + 2] : b;
        float c1 = a + (b - before) / 6, c2 = b - (after - a) / 6;
        h->line[x] = u * u * u * a + 3 * u * u * t * c1 + 3 * u * t * t * c2 + t * t * t * b;
    }
}

static void draw_fill(hours_t *h, style_ramp_t color)
{
    int   high = h->over.h;
    float top = (float)high;
    for (int x = 0; x < W; x++) {
        top = isnan(h->line[x]) ? top : LV_MIN(top, h->line[x]);
    }
    for (int x = 0; x < W; x++) {
        for (int y = isnan(h->line[x]) ? high : (int)h->line[x]; y < high; y++) {
            float down = ((float)y + .5f - top) / ((float)high - top);
            float cover = LV_CLAMP(0.0f, (float)y + 1 - h->line[x], 1.0f);
            overlay_mix(pixel(&h->over, x, y), overlay_ramp(color.from, color.to, down), cover * FILL_OPA * LV_CLAMP(0.0f, 1 - down, 1.0f));
        }
    }
}

static void draw_line(hours_t *h, style_ramp_t color)
{
    constexpr float REACH = OUTLINE_WIDTH / 2 + 1;
    lv_color_t outline = weather_ink(STYLE_CHART_OUTLINE, h->old);
    for (int x = 0; x < W; x++) {
        int y0, y1;
        overlay_line_rows(h->line, W, h->over.h, x, REACH, &y0, &y1);
        for (int y = y0; y <= y1; y++) {
            float d = overlay_line_distance(h->line, W, x, y, REACH);
            uint8_t *p = pixel(&h->over, x, y);
            overlay_mix(p, outline, overlay_cover(d - OUTLINE_WIDTH / 2) * OUTLINE_OPA);
            overlay_mix(p, overlay_ramp(color.from, color.to, ((float)y + .5f - COLOR_TOP) / ((float)h->over.h - COLOR_TOP)),
                        overlay_cover(d - LINE_WIDTH / 2));
        }
    }
}

/* Where it is now, at the start of the line. */
static void draw_dot(hours_t *h)
{
    float cy = h->line[(int)HOUR_X];
    if (isnan(cy)) {
        return;
    }
    for (int y = LV_MAX((int)(cy - DOT - 1), 0); y < h->over.h && (float)y < cy + DOT + 1; y++) {
        for (int x = (int)(HOUR_X - DOT - 1); (float)x < HOUR_X + DOT + 1; x++) {
            float d = hypotf((float)x + .5f - HOUR_X, (float)y + .5f - cy);
            overlay_mix(pixel(&h->over, x, y), weather_ink(STYLE_CHART_OUTLINE, h->old), overlay_cover(d - DOT));
            overlay_mix(pixel(&h->over, x, y), weather_ink(STYLE_TEXT, h->old), overlay_cover(d - DOT_INSIDE));
        }
    }
}

/* They lie on the shade of the night, so they are drawn into this picture and are not pictures of their own. */
static void draw_picture(hours_t *h, int x, weather_glyph_t kind)
{
    uint8_t *under = h->scratch + weather_draw_memory(PICTURE);
    size_t stride = (size_t)W * 3, row = (size_t)PICTURE * 3;
    for (int y = 0; h->old && y < PICTURE; y++) {
        memcpy(under + (size_t)y * row, pixel(&h->over, x, PICTURE_Y + y), row);
    }
    weather_draw_still(h->scratch, PICTURE, kind, pixel(&h->over, x, PICTURE_Y), stride);
    for (int y = 0; h->old && y < PICTURE; y++) {
        uint8_t *p = pixel(&h->over, x, PICTURE_Y + y);
        for (size_t i = 0; i < row; i++) {
            p[i] = (uint8_t)((p[i] + under[(size_t)y * row + i]) / 2);
        }
    }
}

static void draw(hours_t *h)
{
    const weather_chart_t *d = &h->data;
    style_ramp_t color = h->old ? style_dim_ramp(STYLE_TEMPERATURE, STYLE_BACKGROUND) : STYLE_TEMPERATURE;
    find_line(h);
    overlay_begin(&h->over);
    draw_nights(h);
    draw_fill(h, color);
    for (int i = 0; i < d->count; i++) {
        if (d->rain[i] > 0) {
            draw_bar(h, hour_x(i) - BAR_W / 2, (float)d->rain[i] * h->m->bar_scale);
        }
    }
    draw_line(h, color);
    if (d->from_now) {
        draw_dot(h);
    }
    for (int i = 0; i < MARKS; i++) {
        draw_picture(h, (int)hour_x(i * STEP) - PICTURE / 2, (weather_glyph_t)d->glyph[i * STEP]);
    }
    overlay_end(&h->over);
}

static void redraw_cb(lv_event_t *e)
{
    hours_t *h = lv_event_get_user_data(e);
    if (h->drawn) {
        draw(h);
    }
}

/* ---- the block ---- */

void weather_chart_build(lv_obj_t *page, bool old, bool bar)
{
    ch.bar = bar;
    const heights_t *m = &HEIGHTS[bar];
    const layout_rect_t at = layout_grid(bar)->weather_chart;
    ch.hours = lv_malloc_zeroed(sizeof *ch.hours + weather_draw_memory(PICTURE) + PICTURE * PICTURE * 3);
    if (ch.hours != nullptr && !overlay_init(&ch.hours->over, page, at.x + 1, at.y + TOP, W, m->h, redraw_cb)) {
        lv_free(ch.hours);
        ch.hours = nullptr;
    }
    if (ch.hours != nullptr) {
        ch.hours->old = old;
        ch.hours->m = m;
    }
    for (int i = 0; i < MARKS; i++) {
        int x = at.x + 1 + (int)(hour_x(i * STEP) + .5f);
        ch.degrees[i] = text_at(page, x + DEGREES_X, at.y + DEGREES_Y, LV_TEXT_ALIGN_LEFT, STYLE_TITLE, weather_ink(STYLE_TEXT, old));
        ch.time[i] = text_at(page, x + TIME_X, at.y + m->time, LV_TEXT_ALIGN_LEFT, STYLE_LABEL, weather_ink(STYLE_QUIET, old));
    }
    ch.chance = text_at(page, 0, at.y + m->chance, LV_TEXT_ALIGN_CENTER, STYLE_LABEL, weather_ink(STYLE_TEXT, old));
}

void weather_chart_refresh(const weather_chart_t *d, bool fahrenheit, bool use24)
{
    char words[16];
    for (int i = 0; i < MARKS; i++) {
        int hour = i * STEP;
        opt_i16_t tenths = {};
        if (!isnan(d->temp[hour])) {
            tenths = (opt_i16_t){.valid = true, .v = (int16_t)lroundf(d->temp[hour] * 10)};
        }
        weather_degrees_text(words, sizeof words, tenths, fahrenheit);
        text_set(ch.degrees[i], words);
        if (hour == 0 && d->from_now) {
            snprintf(words, sizeof words, "Now");
        } else {
            weather_time_text(words, sizeof words, d->minute[hour], use24);
        }
        text_set(ch.time[i], words);
    }
    words[0] = '\0';
    if (d->peak >= 0) {
        snprintf(words, sizeof words, "%d%%", d->rain[d->peak]);
        int x = (int)LV_CLAMP((float)CHANCE_EDGE, hour_x(d->peak), (float)(W - CHANCE_EDGE));
        lv_obj_set_x(ch.chance, layout_grid(ch.bar)->weather_chart.x + 1 + x);
    }
    text_set(ch.chance, words);
    hours_t *h = ch.hours;
    if (h != nullptr && (!h->drawn || memcmp(&h->data, d, sizeof *d) != 0)) {
        h->data = *d;
        h->drawn = true;
        draw(h);
    }
}
