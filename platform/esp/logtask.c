/* The saved log on the board: the task that writes it to the card, ESP-IDF's own warnings and errors, the lines kept
 * across a reset, and the memory line. What goes where is core/logsave.c. */
#include <stdio.h>
#include <string.h>

#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/task.h"

#include "board.h"
#include "card.h"
#include "internal.h"

#define RUN_MS      200
#define CARD_AFTER  8000        /* the radio has started the card's controller by then */
#define HEALTH_MS   60'000
#define BUFFER      (16 * 1024)
#define RESERVE     (64ULL * 1024 * 1024)
#define KEPT_LINES  20
#define STACK       8192        /* in PSRAM */

static logsave_t      saver;
static vprintf_like_t serial;

/* Survives a reset, not a power cut; each line in it is checked by itself. */
static RTC_NOINIT_ATTR uint32_t kept[KEPT_LINES * LOGSAVE_KEEP_SLOT / sizeof(uint32_t)];

static uint32_t uptime_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

const char *board_reset_reason(void)
{
    switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return "power on";
    case ESP_RST_EXT: return "reset pin";
    case ESP_RST_SW: return "restart by the program";
    case ESP_RST_PANIC: return "crash";
    case ESP_RST_INT_WDT: return "interrupt watchdog";
    case ESP_RST_TASK_WDT: return "task watchdog";
    case ESP_RST_WDT: return "watchdog";
    case ESP_RST_DEEPSLEEP: return "deep sleep";
    case ESP_RST_BROWNOUT: return "low voltage";
    case ESP_RST_USB: return "USB";
    case ESP_RST_JTAG: return "JTAG";
    default: return "not known";
    }
}

/* Every line ESP-IDF prints goes on to the serial port; its warnings and errors, "W (123) tag: text", are saved too.
 * The program's own lines (services.c) start otherwise and reach the log through the logger's sink. */
static int hook(const char *fmt, va_list ap)
{
    va_list copy;
    va_copy(copy, ap);
    int r = serial(fmt, ap);
    if ((fmt[0] == 'E' || fmt[0] == 'W') && fmt[1] == ' ' && fmt[2] == '(' && !xPortInIsrContext() &&
        xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        char text[200];
        vsnprintf(text, sizeof text, fmt, copy);
        const char *from = strstr(text, ") ");
        if (from != nullptr) {
            size_t n = strlen(text);
            while (n > 0 && text[n - 1] == '\n') {
                text[--n] = '\0';
            }
            logsave_add(&saver, fmt[0] == 'E' ? HAL_LOG_ERROR : HAL_LOG_WARN, uptime_ms(), from + 2);
        }
    }
    va_end(copy);
    return r;
}

static void health(void)
{
    char line[200];
    snprintf(line, sizeof line, "health: up %llu s, internal free %u, lowest %u, largest block %u, psram free %u",
             (unsigned long long)(esp_timer_get_time() / 1'000'000),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    logsave_add(&saver, HAL_LOG_INFO, uptime_ms(), line);
}

static void before_restart(void)
{
    logsave_flush(&saver, uptime_ms());
}

static void task(void *arg)
{
    (void)arg;
    uint32_t next_health = 10'000;
    bool     hooked_restart = false;
    while (true) {
        vTaskDelay(pdMS_TO_TICKS(RUN_MS));
        uint32_t now = uptime_ms();
        if ((int32_t)(now - next_health) >= 0) {
            next_health = now + HEALTH_MS;
            health();
        }
        if (now < CARD_AFTER) {
            continue;
        }
        logsave_run(&saver, now);
        /* Registered late on purpose: the last one registered runs first, before the radio takes the controller down. */
        if (!hooked_restart && logsave_state(&saver) == LOGSAVE_SAVING) {
            hooked_restart = esp_register_shutdown_handler(before_restart) == ESP_OK;
        }
    }
}

logsave_t *board_log_start(void)
{
    char *a = heap_caps_malloc(BUFFER, MALLOC_CAP_SPIRAM), *b = heap_caps_malloc(BUFFER, MALLOC_CAP_SPIRAM);
    const hal_lock_t *lock = board_lock_new(), *writer = board_lock_new();
    if (a == nullptr || b == nullptr || lock == nullptr || writer == nullptr) {
        return nullptr;
    }
    logsave_init(&saver, &(logsave_cfg_t){.fs = card_logfs(), .lock = lock, .writer = writer, .lines = {a, b},
                                          .cap = BUFFER, .keep = kept, .keep_size = sizeof kept, .reserve = RESERVE});
    serial = esp_log_set_vprintf(hook);
    if (xTaskCreatePinnedToCoreWithCaps(task, "log", STACK, nullptr, 2, nullptr, 1, MALLOC_CAP_SPIRAM) != pdPASS) {
        return nullptr;
    }
    return &saver;
}
