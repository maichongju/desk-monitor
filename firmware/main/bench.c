/* Commands on the serial port, one a line, each answered with "OK" when done:
 *   page N | settings 0/1 | menu 0/1 | cover N | weather N | slide 0/1 | state
 *   tap X Y | drag X0 Y0 X1 Y1 MS [HOLD_MS] | release | wiggle X0 X1 Y MS | twice X0 X1 GAP X2 X3 [KEEP] | swipemenu GAP
 *   redraw N | busy MS | dump | frame | mem */
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "bench.h"
#include "cover.h"
#include "lvgl.h"
#include "menu.h"
#include "probe.h"
#include "sample_data.h"
#include "shell.h"
#include "slide.h"

#define STEP_MS 5

typedef struct {
    const char *name;
    int         arg, count;
} ui_cmd_t;

/* Where the pages are, for following a slide. */
static void trace(void *p)
{
    lv_obj_t *screen = lv_screen_active(), *tv = nullptr;
    for (uint32_t i = 0; i < lv_obj_get_child_count(screen); i++) {
        lv_obj_t *child = lv_obj_get_child(screen, (int32_t)i);
        if (lv_obj_check_type(child, &lv_tileview_class)) {
            tv = child;
        }
    }
    printf("TRACE %d ms: scroll %d sliding %d page %d menu %d steps %u\n", *(int *)p, tv ? (int)lv_obj_get_scroll_x(tv) : -1,
           slide_active(), shell_page(), menu_shown(), (unsigned)slide_stats().frames);
}

static void on_ui(void *p)
{
    ui_cmd_t *c = p;
    if (!strcmp(c->name, "page")) {
        shell_show_page(c->arg);
    } else if (!strcmp(c->name, "settings")) {
        shell_show_settings(c->arg);
    } else if (!strcmp(c->name, "menu")) {
        int64_t start = board_us();
        shell_show_menu(c->arg);
        lv_refr_now(nullptr);
        printf("MENU %s drawn in %lld us\n", c->arg ? "open" : "close", (long long)(board_us() - start));
    } else if (!strcmp(c->name, "cover")) {
        shell_show_cover((cover_kind_t)c->arg);
    } else if (!strcmp(c->name, "weather")) {
        sample_data_weather(c->arg);
    } else if (!strcmp(c->name, "slide")) {
        slide_enable(c->arg);
    } else if (!strcmp(c->name, "state")) {
        printf("STATE page %d menu %d cover %d sliding %d, unix time %lld, backlight %d\n", shell_page(), menu_shown(), (int)cover_shown(),
               slide_active(), (long long)time(nullptr), board_light());
    } else if (!strcmp(c->name, "redraw")) {
        display_stats_t before = display_stats();
        uint64_t total = 0, most = 0;
        for (int i = 0; i < c->count; i++) {
            lv_obj_invalidate(lv_screen_active());
            lv_obj_invalidate(lv_layer_top());
            int64_t start = board_us();
            lv_refr_now(nullptr);
            uint64_t us = (uint64_t)(board_us() - start);
            total += us;
            most = us > most ? us : most;
        }
        display_stats_t after = display_stats();
        printf("REDRAW page %d: mean %llu us, worst %llu, of it copy %llu, wait %llu\n", shell_page(),
               (unsigned long long)(total / c->count), (unsigned long long)most,
               (unsigned long long)((after.copy_us - before.copy_us) / c->count),
               (unsigned long long)((after.wait_us - before.wait_us) / c->count));
    }
}

static uint32_t frames(void)
{
    return display_stats().frames + slide_stats().frames;
}

/* The finger goes down, rests, moves in a straight line, stays `hold_ms` and (hold_ms >= 0) lifts. */
static void drag(int x0, int y0, int x1, int y1, int ms, int hold_ms)
{
    touch_inject(x0, y0, true);
    probe_sleep_ms(50);
    uint32_t at_start = frames(), slid = slide_stats().frames, drawn = display_stats().frames;
    int64_t  start = board_us(), first = 0, now = start;
    int      x = x0, y = y0;
    int64_t  slide_first = 0, drawn_first = 0;
    while (x != x1 || y != y1) {
        now = board_us();
        int t = (int)((now - start) / 1000) + STEP_MS;
        t = t > ms ? ms : t;
        x = x0 + (x1 - x0) * t / ms;
        y = y0 + (y1 - y0) * t / ms;
        touch_inject(x, y, true);
        for (int i = 0; i < STEP_MS; i++) {
            probe_sleep_ms(1);
            if (first == 0 && frames() != at_start) {
                first = board_us();
            }
            if (drawn_first == 0 && display_stats().frames != drawn) {
                drawn_first = board_us();
            }
            if (slide_first == 0 && slide_stats().frames != slid) {
                slide_first = board_us();
            }
        }
    }
    int64_t moved = board_us() - start;
    printf("DRAG %d ms: slide frames %u, drawn frames %u, first movement after %lld us\n", (int)(moved / 1000),
           (unsigned)(slide_stats().frames - slid), (unsigned)(display_stats().frames - drawn),
           first ? (long long)(first - start) : -1);
    printf("DRAG first slide frame %lld us, first drawn frame %lld us\n", slide_first ? (long long)(slide_first - start) : -1,
           drawn_first ? (long long)(drawn_first - start) : -1);
    if (hold_ms >= 0) {
        probe_sleep_ms((uint32_t)hold_ms);
        touch_inject(x1, y1, false);
    }
}

/* Back and forth between two places without lifting, to count how many pictures a second follow the finger. */
static void wiggle(int x0, int x1, int y, int ms)
{
    constexpr int SWEEP_MS = 600;
    touch_inject(x0, y, true);
    probe_sleep_ms(50);
    int64_t  start = board_us(), counting = 0;
    uint32_t slid = 0, drawn = 0;
    uint64_t draw_us = 0, busy = 0;
    int      t = 0;
    while (t < ms) {
        t = (int)((board_us() - start) / 1000);
        int phase = t % (2 * SWEEP_MS);
        int part = phase < SWEEP_MS ? phase : 2 * SWEEP_MS - phase;
        touch_inject(x0 + (x1 - x0) * part / SWEEP_MS, y, true);
        if (counting == 0 && t >= 300) {
            counting = board_us();
            slid = slide_stats().frames;
            drawn = display_stats().frames;
            draw_us = slide_stats().draw_us;
            busy = board_ui_busy_us();
        }
        probe_sleep_ms(STEP_MS);
    }
    if (counting != 0) {
        double   seconds = (double)(board_us() - counting) / 1e6;
        uint32_t s = slide_stats().frames - slid, d = display_stats().frames - drawn;
        printf("WIGGLE %.1f s: %.1f slide steps/s (copy %llu us each), %.1f drawn steps/s, ui busy %.0f%%\n", seconds,
               s / seconds, s ? (unsigned long long)((slide_stats().draw_us - draw_us) / s) : 0, d / seconds,
               (double)(board_ui_busy_us() - busy) / 1e4 / seconds);
    }
    touch_inject(x0, y, false);
}

static unsigned steps_before;
static int64_t  step_shown;   /* when the first step after `steps_before` was seen */

/* The finger goes from x0 to x1 in `ms` and, with `hold_ms` 0 or more, lifts after that. Where the pages are is noted
 * every 40 ms of what follows the start. */
static void stroke(int x0, int x1, int ms, int64_t since, int64_t *noted)
{
    int64_t start = board_us();
    for (int t = 0; t <= ms; t = (int)((board_us() - start) / 1000)) {
        touch_inject(x0 + (x1 - x0) * t / (ms > 0 ? ms : 1), 226, true);
        probe_sleep_ms(STEP_MS);
        if (step_shown == 0 && slide_stats().frames > steps_before) {
            step_shown = board_us();
        }
        int at = (int)((board_us() - since) / 1000);
        if (board_us() - *noted > 40'000) {
            *noted = board_us();
            probe_on_ui(trace, &at);
        }
    }
    touch_inject(x1, 226, true);
}

static void follow(int ms, int64_t since)
{
    int64_t end = board_us() + ms * 1000;
    while (board_us() < end) {
        int at = (int)((board_us() - since) / 1000);
        probe_on_ui(trace, &at);
        probe_sleep_ms(40);
    }
}

/* Two swipes, the second `gap` ms after the first lifts. x2 == x3 is a tap. With `keep` the second stays down. */
static void twice(int x0, int x1, int gap, int x2, int x3, int keep)
{
    int64_t since = board_us(), noted = 0;
    stroke(x0, x1, 150, since, &noted);
    touch_inject(x1, 226, false);
    probe_sleep_ms((uint32_t)gap);
    steps_before = slide_stats().frames;
    step_shown = 0;
    int64_t pressed = board_us();
    stroke(x2, x3, x2 == x3 ? 60 : 250, since, &noted);
    printf("SECOND gap %d first step after %d ms\n", gap, step_shown != 0 ? (int)((step_shown - pressed) / 1000) : -1);
    if (keep) {
        follow(300, since);
        return;
    }
    touch_inject(x3, 226, false);
    follow(900, since);
}

/* A swipe, and `gap` ms after it lifts the menu is pulled down from the top. */
static void swipe_menu(int gap)
{
    int64_t since = board_us(), noted = 0;
    stroke(1000, 400, 150, since, &noted);
    touch_inject(400, 226, false);
    probe_sleep_ms((uint32_t)gap);
    for (int y = 4; y <= 330; y += 8) {
        touch_inject(640, y, true);
        probe_sleep_ms(8);
    }
    follow(500, since);   /* the finger stays down */
    touch_inject(640, 330, false);
    follow(400, since);
}

static void busy(int ms)
{
    display_stats_t before = display_stats();
    uint64_t        busy_before = board_ui_busy_us(), step_before = board_ui_step_us();
    (void)board_ui_step_worst_us();
    int64_t         start = board_us();
    probe_sleep_ms((uint32_t)ms);
    display_stats_t after = display_stats();
    double          seconds = (double)(board_us() - start) / 1e6;
    uint32_t        n = after.frames - before.frames;
    printf("BUSY %.1f s: %.1f frames/s, lvgl %.1f ms/s, of it copy %.1f, wait %.1f; page refresh %.1f ms/s, worst %.1f ms\n",
           seconds, n / seconds, (double)(board_ui_busy_us() - busy_before) / 1e3 / seconds,
           (double)(after.copy_us - before.copy_us) / 1e3 / seconds, (double)(after.wait_us - before.wait_us) / 1e3 / seconds,
           (double)(board_ui_step_us() - step_before) / 1e3 / seconds, (double)board_ui_step_worst_us() / 1e3);
}

static void script(void)
{
    static char line[96];
    printf("BENCH ready\n");
    while (true) {
        probe_line(line, sizeof line);
        char name[16] = {};
        int  a[6] = {};
        int  n = sscanf(line, "%15s %d %d %d %d %d %d", name, &a[0], &a[1], &a[2], &a[3], &a[4], &a[5]) - 1;
        if (!strcmp(name, "tap")) {
            touch_inject(a[0], a[1], true);
            probe_sleep_ms(80);
            touch_inject(a[0], a[1], false);
        } else if (!strcmp(name, "drag")) {
            drag(a[0], a[1], a[2], a[3], a[4] > 0 ? a[4] : 300, n > 5 ? a[5] : 0);
        } else if (!strcmp(name, "twice")) {
            twice(a[0], a[1], a[2], a[3], a[4], a[5]);
        } else if (!strcmp(name, "swipemenu")) {
            swipe_menu(a[0]);
        } else if (!strcmp(name, "release")) {
            touch_inject(a[0], a[1], false);
        } else if (!strcmp(name, "wiggle")) {
            wiggle(a[0], a[1], a[2], a[3]);
        } else if (!strcmp(name, "busy")) {
            busy(a[0]);
        } else if (!strcmp(name, "dump") || !strcmp(name, "frame")) {
            probe_dump(name[0] == 'f');
        } else if (!strcmp(name, "mem")) {
            probe_memory();
        } else {
            probe_on_ui(on_ui, &(ui_cmd_t){.name = name, .arg = a[0], .count = a[0] > 0 ? a[0] : 1});
        }
        printf("OK %s\n", line);
    }
}

void bench_start(void)
{
    probe_start(script);
}
