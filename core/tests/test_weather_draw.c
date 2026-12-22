#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#include "weather/weather_draw.c" /* the moving parts are private, and their speed is checked below */

enum { PX = 112, GUARD = 64 };

static uint8_t background[PX * PX * 3];

static uint8_t *memory_new(int px)
{
    uint8_t *m = malloc(weather_draw_memory(px) + GUARD);
    memset(m, 0xA5, weather_draw_memory(px) + GUARD);
    return m;
}

static void memory_free(uint8_t *m, int px)
{
    for (int i = 0; i < GUARD; i++) {
        assert(m[weather_draw_memory(px) + (size_t)i] == 0xA5);
    }
    free(m);
}

/* Drawing only what changed must give the same picture as drawing all of it, and the returned box must hold every
 * change: LVGL redraws nothing else. */
static void check_frames(weather_glyph_t kind, weather_align_t align)
{
    static uint8_t before[PX * PX * 3];
    uint8_t *ma = memory_new(PX), *mb = memory_new(PX);
    weather_draw_t a, b;
    weather_draw_begin(&a, ma, PX, kind, align, background, PX * 3);
    weather_box_t box = weather_draw_frame(&a, 0);
    assert(box.x0 == 0 && box.y0 == 0 && box.x1 == PX && box.y1 == PX);
    for (uint32_t ms = 33; ms < 9000; ms += 171) {
        memcpy(before, a.out, sizeof before);
        box = weather_draw_frame(&a, ms);
        for (int y = 0; y < PX; y++) {
            for (int x = 0; x < PX; x++) {
                bool in = x >= box.x0 && x < box.x1 && y >= box.y0 && y < box.y1;
                size_t at = (size_t)(y * PX + x) * 3;
                assert(in || memcmp(before + at, a.out + at, 3) == 0);
            }
        }
        weather_draw_begin(&b, mb, PX, kind, align, background, PX * 3);
        weather_draw_frame(&b, ms);
        assert(memcmp(a.out, b.out, (size_t)PX * PX * 3) == 0);
    }
    memory_free(ma, PX);
    memory_free(mb, PX);
}

/* Smooth means no part moves more than about a pixel between two frames while it can be seen. */
static float check_steps(weather_glyph_t kind)
{
    uint8_t *m = memory_new(PX);
    weather_draw_t w;
    weather_draw_begin(&w, m, PX, kind, WEATHER_ALIGN_CENTER, background, PX * 3);
    const scene_t *s = scene_of(kind);
    uint32_t step = weather_draw_interval(kind);
    float most = 0;
    for (uint32_t ms = 0; step > 0 && ms < 50000; ms += step) {
        part_t a[PARTS_MAX], b[PARTS_MAX];
        int n = parts_at(&w, s, ms, false, a), n2 = parts_at(&w, s, ms + step, false, b);
        for (int i = 0; n == n2 && i < n; i++) {
            float d = hypotf(b[i].ax - a[i].ax, b[i].ay - a[i].ay);
            if (d < 10) {   /* more is a drop that starts again, hidden behind the cloud */
                most = fmaxf(most, d);
            } else {
                assert(a[i].opa < 40);
            }
        }
    }
    memory_free(m, PX);
    return most;
}

static int differs(const uint8_t *a, const uint8_t *b, size_t n)
{
    int d = 0;
    for (size_t i = 0; i < n; i++) {
        d += a[i] != b[i];
    }
    return d;
}

int main(void)
{
    for (size_t i = 0; i < sizeof background; i++) {
        background[i] = (uint8_t)(i * 7 / 300);
    }
    for (int k = WEATHER_GLYPH_CLEAR_DAY; k < WEATHER_GLYPH_COUNT; k++) {
        check_frames((weather_glyph_t)k, WEATHER_ALIGN_RIGHT);
        float step = check_steps((weather_glyph_t)k);
        printf("kind %2d: largest step %.2f px, a frame every %u ms\n", k, step,
               (unsigned)weather_draw_interval((weather_glyph_t)k));
        assert(step < 1.25f);
        assert((weather_draw_interval((weather_glyph_t)k) == 0) == (k == WEATHER_GLYPH_OVERCAST));

        static const int sizes[] = {48, 80, 112};
        for (int i = 0; i < 3; i++) {
            int px = sizes[i];
            uint8_t *m = memory_new(px), pixels[PX * PX * 3];
            memcpy(pixels, background, sizeof pixels);
            weather_draw_still(m, px, (weather_glyph_t)k, pixels, (size_t)px * 3);
            assert(differs(pixels, background, (size_t)(px * px) * 3) > px * px / 4);
            assert(differs(pixels + px * px * 3, background + px * px * 3, sizeof pixels - (size_t)(px * px) * 3) == 0);
            memory_free(m, px);
        }
    }

    /* An unknown code shows the background and nothing else. */
    uint8_t *m = memory_new(PX);
    weather_draw_t w;
    weather_draw_begin(&w, m, PX, WEATHER_GLYPH_NONE, WEATHER_ALIGN_LEFT, background, PX * 3);
    weather_draw_frame(&w, 1234);
    assert(memcmp(w.out, background, sizeof background) == 0);
    assert(weather_draw_interval(WEATHER_GLYPH_NONE) == 0);
    memory_free(m, PX);
    printf("weather_draw ok\n");
    return 0;
}
