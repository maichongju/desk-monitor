/* The UI task: screen, touch and LVGL, then the program's turns. It runs on core 0, where the panel's interrupt is taken. */
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "board.h"
#include "internal.h"

#define UI_STACK  20480   /* about 7 KB of it has been seen in use */
#define HEALTH_MS 60'000

static const char *TAG = "health";
static uint64_t    busy_us, step_us, step_worst_us;

static void (*start_app)(void);
static void (*step_app)(uint32_t now_ms);

uint64_t board_ui_busy_us(void)
{
    return busy_us;
}

uint64_t board_ui_step_us(void)
{
    return step_us;
}

uint64_t board_ui_step_worst_us(void)
{
    uint64_t worst = step_worst_us;
    step_worst_us = 0;
    return worst;
}

/* Once a minute, so that shrinking memory or a filling stack shows in the log. */
static void health(void)
{
    ESP_LOGI(TAG, "up %llu s, internal free %u (smallest %u), psram free %u (smallest %u), ui stack unused %u",
             (unsigned long long)(board_us() / 1'000'000), (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM), (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM),
             (unsigned)uxTaskGetStackHighWaterMark(nullptr));
}

static void ui_task(void *arg)
{
    (void)arg;
    panel_start();
    lv_display_t *disp = display_start();
    touch_start(disp);
    start_app();
    uint32_t next_health = 0;
    while (true) {
        int64_t  start = board_us();
        uint32_t wait = lv_timer_handler();
        int64_t handled = board_us();
        busy_us += (uint64_t)(handled - start);
        step_app(lv_tick_get());
        uint64_t stepped = (uint64_t)(board_us() - handled);
        step_us += stepped;
        step_worst_us = stepped > step_worst_us ? stepped : step_worst_us;
        probe_poll();
        if (lv_tick_get() >= next_health) {
            next_health = lv_tick_get() + HEALTH_MS;
            health();
        }
        vTaskDelay(pdMS_TO_TICKS(LV_CLAMP(1, wait, 8)));
    }
}

void board_run(void (*start)(void), void (*step)(uint32_t now_ms))
{
    start_app = start;
    step_app = step;
    BaseType_t made = xTaskCreatePinnedToCore(ui_task, "ui", UI_STACK, nullptr, 5, nullptr, 0);
    assert(made == pdPASS);
}
