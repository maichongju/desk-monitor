/* The board's clock, locks, tasks, random numbers and log output (hal.h). */
#include <stdio.h>
#include <sys/time.h>
#include <time.h>

#include "esp_attr.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "board.h"
#include "internal.h"

static bool utc_known;
static RTC_NOINIT_ATTR uint32_t kept[3];

int64_t board_us(void)
{
    return esp_timer_get_time();
}

static uint32_t now_ms(void *ctx)
{
    (void)ctx;
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static void sleep_ms(void *ctx, uint32_t ms)
{
    (void)ctx;
    vTaskDelay(pdMS_TO_TICKS(ms));
}

static int64_t unix_s(void *ctx)
{
    (void)ctx;
    int64_t unix_ms;
    if (board_net_unix_ms(&unix_ms)) {   /* also while the chip's clock holds a time set by hand */
        return unix_ms / 1000;
    }
    return utc_known ? (int64_t)time(nullptr) : 0;
}

const hal_clock_t *board_clock(void)
{
    static const hal_clock_t CLOCK = {.now_ms = now_ms, .sleep_ms = sleep_ms, .unix_s = unix_s};
    return &CLOCK;
}

void board_clock_set_ms(int64_t ms, bool utc)
{
    struct timeval tv = {.tv_sec = (time_t)(ms / 1000), .tv_usec = (suseconds_t)(ms % 1000 * 1000)};
    settimeofday(&tv, nullptr);
    utc_known = utc;
}

int64_t board_clock_ms(void)
{
    struct timeval tv;
    gettimeofday(&tv, nullptr);
    return (int64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}

void board_clock_trust_utc(void)
{
    utc_known = true;
}

void board_on_restart(void (*fn)(void))
{
    (void)esp_register_shutdown_handler(fn);
}

void board_restart(void)
{
    esp_restart();
}

uint32_t *board_kept_words(void)
{
    static bool looked;
    if (!looked) {
        looked = true;
        if (esp_reset_reason() == ESP_RST_POWERON) {
            kept[0] = kept[1] = kept[2] = 0;
        }
    }
    return kept;
}

static void lock(void *ctx)
{
    xSemaphoreTake(ctx, portMAX_DELAY);
}

static void unlock(void *ctx)
{
    xSemaphoreGive(ctx);
}

const hal_lock_t *board_lock_new(void)
{
    hal_lock_t *l = pvPortMalloc(sizeof *l);
    SemaphoreHandle_t mutex = xSemaphoreCreateMutex();
    if (l == nullptr || mutex == nullptr) {
        return nullptr;
    }
    *l = (hal_lock_t){.ctx = mutex, .lock = lock, .unlock = unlock};
    return l;
}

typedef struct {
    hal_task_fn_t entry;
    void         *arg;
} job_t;

static void job_run(void *p)
{
    job_t job = *(job_t *)p;
    vPortFree(p);
    job.entry(job.arg);
    vTaskDeleteWithCaps(nullptr);
}

static bool spawn(void *ctx, const char *name, hal_task_fn_t entry, void *arg)
{
    (void)ctx;
    job_t *job = pvPortMalloc(sizeof *job);
    if (job == nullptr) {
        return false;
    }
    *job = (job_t){entry, arg};
    /* A secure request needs some kilobytes of stack, and the printer's sign-in some more beside it; PSRAM has room,
     * internal RAM does not. */
    if (xTaskCreateWithCaps(job_run, name, 16'384, job, 4, nullptr, MALLOC_CAP_SPIRAM) != pdPASS) {
        vPortFree(job);
        return false;
    }
    return true;
}

const hal_runner_t *board_runner(void)
{
    static const hal_runner_t RUNNER = {.spawn = spawn};
    return &RUNNER;
}

static bool fill(void *ctx, void *buf, size_t len)
{
    (void)ctx;
    /* True random: the ESP32-P4 has no radio of its own and keeps its noise source on from start (ESP-IDF, "Random
     * Number Generation"). The pairing code and token come from here. */
    esp_fill_random(buf, len);
    return true;
}

const hal_random_t *board_random(void)
{
    static const hal_random_t RANDOM = {.fill = fill};
    return &RANDOM;
}

static void write_line(void *ctx, hal_log_level_t level, uint32_t ms, const char *tag, const char *msg)
{
    (void)ctx;
    (void)ms;
    static const esp_log_level_t LEVELS[] = {ESP_LOG_ERROR, ESP_LOG_WARN, ESP_LOG_INFO, ESP_LOG_INFO};   /* the logger filters */
    esp_log_level_t l = LEVELS[level <= HAL_LOG_DEBUG ? level : HAL_LOG_DEBUG];
    esp_log_write(l, tag, "%c (%lu) %s: %s\n", "EWID"[level <= HAL_LOG_DEBUG ? level : 3], (unsigned long)esp_log_timestamp(),
                  tag, msg);
}

const hal_log_sink_t *board_log_sink(void)
{
    static const hal_log_sink_t SINK = {.write = write_line};
    return &SINK;
}

static hal_http_result_t no_network(void *ctx, const hal_http_req_t *req, hal_http_sink_t sink, void *user)
{
    (void)ctx;
    (void)req;
    (void)sink;
    (void)user;
    return (hal_http_result_t){.err = HAL_HTTP_ERR_NETWORK};
}

const hal_http_t *board_http_offline(void)
{
    static const hal_http_t HTTP = {.get = no_network};
    return &HTTP;
}

static int light_now = -1;

int board_light(void)
{
    return light_now;
}

static void set_light(void *ctx, int percent)
{
    (void)ctx;
    static int was = -1;
    light_now = percent;
    if (percent != was) {
        was = percent;
        panel_light(percent);
    }
}

const hal_backlight_t *board_backlight(void)
{
    static const hal_backlight_t LIGHT = {.set = set_light};
    return &LIGHT;
}
