/* LVGL on the panel. LVGL draws into one whole screen in PSRAM, the right way up; what changed is turned into the frame
 * buffer that is not shown, which is then shown. So a half-drawn picture is never on screen. */
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"

#include "internal.h"

#define AREAS 32   /* LVGL never hands over more than its 32 marked areas in one picture */

static uint8_t        *canvas;
static lv_area_t       changed[AREAS], before[AREAS];
static int             changed_count, before_count;
static display_stats_t stats;

/* ---- LVGL's memory ----
 * All of it goes to PSRAM. A page is thousands of pieces of a few dozen bytes, which malloc() would put in internal RAM
 * (CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL): the pages together took more than 100 KB of it, for good. */

#define LVGL_RAM (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)

void *lv_malloc_core(size_t size)
{
    return heap_caps_malloc_prefer(size, 2, LVGL_RAM, MALLOC_CAP_DEFAULT);
}

void *lv_realloc_core(void *p, size_t size)
{
    return heap_caps_realloc_prefer(p, size, 2, LVGL_RAM, MALLOC_CAP_DEFAULT);
}

void lv_free_core(void *p)
{
    heap_caps_free(p);
}

/* The rest of what LVGL asks of its memory: nothing to do here. */
void lv_mem_init(void)
{
}

void lv_mem_deinit(void)
{
}

lv_mem_pool_t lv_mem_add_pool(void *mem, size_t bytes)
{
    (void)mem, (void)bytes;
    return nullptr;
}

void lv_mem_remove_pool(lv_mem_pool_t pool)
{
    (void)pool;
}

void lv_mem_monitor_core(lv_mem_monitor_t *monitor)
{
    (void)monitor;
}

lv_result_t lv_mem_test_core(void)
{
    return LV_RESULT_OK;
}

/* ---- the screen ---- */

static void copy_area(const lv_area_t *a)
{
    panel_copy(canvas, SCREEN_W, SCREEN_H, a->x1, a->y1, lv_area_get_width(a), lv_area_get_height(a), a->x1, a->y1);
}

void display_catch_up(void)
{
    for (int i = 0; i < before_count; i++) {
        copy_area(&before[i]);
    }
    before_count = 0;
}

static void flush(lv_display_t *disp, const lv_area_t *area, uint8_t *pixels)
{
    (void)pixels;
    int64_t start = board_us();
    copy_area(area);
    if (changed_count < AREAS) {
        changed[changed_count++] = *area;
    }
    if (lv_display_flush_is_last(disp)) {
        display_catch_up();   /* what the last picture changed, which this buffer has not seen */
        int64_t drawn = board_us();
        panel_flip();
        stats.wait_us += (uint64_t)(board_us() - drawn);
        stats.copy_us += (uint64_t)(drawn - start);
        stats.frames++;
        memcpy(before, changed, sizeof changed);
        before_count = changed_count;
        changed_count = 0;
    } else {
        stats.copy_us += (uint64_t)(board_us() - start);
    }
    lv_display_flush_ready(disp);
}

static uint32_t tick(void)
{
    return (uint32_t)(board_us() / 1000);
}

static void log_line(lv_log_level_t level, const char *line)
{
    (void)level;
    ESP_LOGW("lvgl", "%s", line);
}

const uint8_t *display_canvas(void)
{
    return canvas;
}

display_stats_t display_stats(void)
{
    return stats;
}

lv_display_t *display_start(void)
{
    lv_init();
    lv_tick_set_cb(tick);
    lv_log_register_print_cb(log_line);
    lv_display_t *disp = lv_display_create(SCREEN_W, SCREEN_H);
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB888);
    lv_display_set_flush_cb(disp, flush);
    canvas = heap_caps_aligned_calloc(LV_DRAW_BUF_ALIGN, 1, FRAME_BYTES, MALLOC_CAP_SPIRAM);
    assert(canvas != nullptr);
    lv_display_set_buffers(disp, canvas, nullptr, FRAME_BYTES, LV_DISPLAY_RENDER_MODE_DIRECT);
    return disp;
}
