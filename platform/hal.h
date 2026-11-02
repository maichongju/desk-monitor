/* Platform layer interfaces. Code above this layer includes only this header; the ESP-IDF and
 * simulator builds each provide an implementation. Interfaces are added as milestones need them. */
#ifndef HAL_H
#define HAL_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Small key-value storage for settings (NVS on the board). Keys are at most 15 characters,
 * the NVS limit, so the simulator behaves the same way. Values are 32-bit integers for now. */
#define HAL_KV_KEY_MAX 15

typedef struct hal_kv {
    void *ctx;
    /* Returns false if the key is not stored. */
    bool (*get_i32)(void *ctx, const char *key, int32_t *out);
    /* Stages a value; it is only durable after commit. Returns false on failure. */
    bool (*set_i32)(void *ctx, const char *key, int32_t value);
    /* Makes staged values durable. Returns false on failure. */
    bool (*commit)(void *ctx);
} hal_kv_t;

/* Log output. The logger in core/ formats each line and hands it to every registered sink; what
 * a sink does with it (console, file, esp_log, ring buffer) is the platform's or caller's choice. */
typedef enum {
    HAL_LOG_ERROR = 0,
    HAL_LOG_WARN,
    HAL_LOG_INFO,
    HAL_LOG_DEBUG
} hal_log_level_t;

typedef struct hal_log_sink {
    void *ctx;
    /* `msg` is one finished line without a trailing newline. `ms` is the monotonic ms clock. */
    void (*write)(void *ctx, hal_log_level_t level, uint32_t ms, const char *tag, const char *msg);
} hal_log_sink_t;

/* Time, locking and tasks, the three things the scheduler and the store need from the system.
 * On the board these wrap esp_timer, a FreeRTOS mutex and xTaskCreate; the simulator is single
 * threaded and cooperative, so its lock is absent and its runner spawns nothing. */
typedef struct hal_clock {
    void *ctx;
    /* Monotonic milliseconds since boot. Wraps after about 49 days; users compare with unsigned
     * subtraction. */
    uint32_t (*now_ms)(void *ctx);
    /* Blocks the calling task for about `ms`. */
    void (*sleep_ms)(void *ctx, uint32_t ms);
} hal_clock_t;

/* A short mutex. Code that takes an optional lock treats nullptr as "single threaded". */
typedef struct hal_lock {
    void *ctx;
    void (*lock)(void *ctx);
    void (*unlock)(void *ctx);
} hal_lock_t;

typedef void (*hal_task_fn_t)(void *arg);

/* Starts a background task that runs `entry(arg)` until it returns. Returns false when the platform
 * has no tasks (the caller then drives the work from its own loop) or cannot create one. */
typedef struct hal_runner {
    void *ctx;
    bool (*spawn)(void *ctx, const char *name, hal_task_fn_t entry, void *arg);
} hal_runner_t;

#ifdef __cplusplus
}
#endif
#endif
