/* probe.h. Only the measuring build (CONFIG_DASH_BENCH) calls any of this. */
#include <stdio.h>
#include <string.h>

#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "esp_cache.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "internal.h"

static void (*job)(void *arg);
static void             *job_arg;
static SemaphoreHandle_t job_done;

/* The UI task calls this between two turns. */
void probe_poll(void)
{
    void (*fn)(void *) = __atomic_load_n(&job, __ATOMIC_ACQUIRE);
    if (fn != nullptr) {
        fn(job_arg);
        __atomic_store_n(&job, nullptr, __ATOMIC_RELEASE);
        xSemaphoreGive(job_done);
    }
}

void probe_on_ui(void (*fn)(void *arg), void *arg)
{
    job_arg = arg;
    __atomic_store_n(&job, fn, __ATOMIC_RELEASE);
    xSemaphoreTake(job_done, portMAX_DELAY);
}

static void script_task(void *arg)
{
    ((void (*)(void))arg)();
    vTaskDelete(nullptr);
}

void probe_start(void (*script)(void))
{
    job_done = xSemaphoreCreateBinary();
    usb_serial_jtag_driver_config_t usb = {.tx_buffer_size = 4096, .rx_buffer_size = 1024};
    ESP_ERROR_CHECK(usb_serial_jtag_driver_install(&usb));
    usb_serial_jtag_vfs_use_driver();
    xTaskCreatePinnedToCore(script_task, "bench", 8192, (void *)script, 3, nullptr, 1);
}

void probe_line(char *out, size_t size)
{
    size_t n = 0;
    while (true) {
        char c;
        if (usb_serial_jtag_read_bytes(&c, 1, portMAX_DELAY) != 1) {
            continue;
        }
        if (c == '\n' || c == '\r') {
            if (n > 0) {
                break;
            }
        } else if (n + 1 < size) {
            out[n++] = c;
        }
    }
    out[n] = 0;
}

void probe_sleep_ms(uint32_t ms)
{
    vTaskDelay(pdMS_TO_TICKS(ms));
}

typedef struct {
    uint8_t *to;
    bool     shown;
} grab_t;

static void grab(void *arg)
{
    grab_t *g = arg;
    if (g->shown) {
        const uint8_t *fb = panel_shown();   /* the PPA wrote it past the cache */
        esp_cache_msync((void *)fb, FRAME_BYTES, ESP_CACHE_MSYNC_FLAG_DIR_M2C);
        memcpy(g->to, fb, FRAME_BYTES);
    } else {
        memcpy(g->to, display_canvas(), FRAME_BYTES);
    }
}

/* Runs of equal pixels as (count, 3 bytes), written as hexadecimal lines starting "D ". */
void probe_dump(bool shown)
{
    uint8_t *copy = heap_caps_malloc(FRAME_BYTES, MALLOC_CAP_SPIRAM);
    if (copy == nullptr) {
        printf("no memory for a dump\n");
        return;
    }
    probe_on_ui(grab, &(grab_t){.to = copy, .shown = shown});
    char   line[2 + 32 * 8 + 2] = "# ";
    size_t used = 2;
    esp_log_level_t level = esp_log_level_get("*");
    esp_log_level_set("*", ESP_LOG_NONE);   /* a log line in the middle of one of these would spoil it */
    for (size_t i = 0, lines = 0; i < FRAME_BYTES;) {
        int n = 1;
        while (n < 255 && i + 3 * (size_t)n < FRAME_BYTES && memcmp(copy + i, copy + i + 3 * n, 3) == 0) {
            n++;
        }
        used += (size_t)snprintf(line + used, sizeof line - used, "%02x%02x%02x%02x", n, copy[i], copy[i + 1], copy[i + 2]);
        i += 3 * (size_t)n;
        if (used >= sizeof line - 10 || i >= FRAME_BYTES) {
            puts(line);
            used = 2;
            if (++lines % 64 == 0) {
                probe_sleep_ms(20);   /* this takes seconds: the watchdog wants the core idle now and then */
            }
        }
    }
    esp_log_level_set("*", level);
    free(copy);
}

void probe_memory(void)
{
    printf("MEM internal free %u min %u largest %u | psram free %u min %u largest %u\n",
           (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
           (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
           (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM),
           (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM));
#if CONFIG_FREERTOS_USE_TRACE_FACILITY
    static TaskStatus_t tasks[32];
    UBaseType_t n = uxTaskGetSystemState(tasks, 32, nullptr);
    for (UBaseType_t i = 0; i < n; i++) {
        printf("STACK %s %u\n", tasks[i].pcTaskName, (unsigned)tasks[i].usStackHighWaterMark);
    }
#endif
}
