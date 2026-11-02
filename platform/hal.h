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

#ifdef __cplusplus
}
#endif
#endif
