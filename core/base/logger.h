/* Logger: levels, tags, any number of caller-chosen sinks. Pure C, no malloc, no platform headers
 * except hal.h. Configure the clock, level and sinks once at startup, before other tasks log. */
#ifndef LOGGER_H
#define LOGGER_H

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "hal.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Every .c file that logs declares its component once, before using the macros:
 *     #define LOG_TAG "net"
 * The tag is the module name, so a typo cannot invent a new component. A file without LOG_TAG
 * does not compile. */

/* 1 prepends "file.c:123 " to every message (costs flash for the file name strings). */
#ifndef LOGGER_SOURCE_LOCATION
#define LOGGER_SOURCE_LOCATION 0
#endif

/* Calls below this level are compiled out. Override with -DLOGGER_MIN_LEVEL=HAL_LOG_INFO. */
#ifndef LOGGER_MIN_LEVEL
#define LOGGER_MIN_LEVEL HAL_LOG_DEBUG
#endif

#define LOGGER_MAX_SINKS 4
#define LOGGER_MAX_TAGS  8
#define LOGGER_TAG_MAX   15
#define LOGGER_LINE_MAX  192   /* longer messages are cut, with a trailing "..." */

/* Monotonic ms clock used for timestamps. NULL (the default) stamps every line with 0. */
void logger_set_clock(uint32_t (*now_ms)(void));

/* A lock for the sinks, so tasks may log at the same time and their lines do not mix. Set it before the first task
 * starts and keep it for good; nullptr (the default) means one task logs. A sink must not log itself. */
void logger_set_lock(const hal_lock_t *lock);

/* Global runtime level, default HAL_LOG_INFO. Lines above it are dropped. */
void logger_set_level(hal_log_level_t level);

/* Override the level for one tag (copied, at most LOGGER_TAG_MAX chars); the override applies
 * both ways, so a tag can be quieter or louder than the global level. Returns false when the
 * table is full. */
bool logger_set_tag_level(const char *tag, hal_log_level_t level);

/* Sinks receive every line that passes the level checks. Returns false when full. The sink struct
 * is copied; its ctx must outlive the logger. */
bool logger_add_sink(const hal_log_sink_t *sink);
void logger_clear_sinks(void);

/* Back to defaults: no sinks, no clock, no tag overrides, level INFO. */
void logger_reset(void);

void logger_write(hal_log_level_t level, const char *tag, const char *fmt, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 3, 4)))
#endif
    ;
/* Same as logger_write with the call site prepended to the message; used by the macros when
 * LOGGER_SOURCE_LOCATION is 1. Only the part after the last '/' or backslash of `file` is kept. */
void logger_write_at(hal_log_level_t level, const char *tag, const char *file, int line,
                     const char *fmt, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 5, 6)))
#endif
    ;
void logger_vwrite(hal_log_level_t level, const char *tag, const char *fmt, va_list ap);

/* Standard line layout for sinks that want text: "[  12.345] I tag: message". */
void logger_format(char *buf, size_t n, hal_log_level_t level, uint32_t ms, const char *tag,
                     const char *msg);

#if LOGGER_SOURCE_LOCATION
#define LOGGER_CALL_(level, ...) logger_write_at(level, LOG_TAG, __FILE__, __LINE__, __VA_ARGS__)
#else
#define LOGGER_CALL_(level, ...) logger_write(level, LOG_TAG, __VA_ARGS__)
#endif

#define LOG_E(...) do { if (LOGGER_MIN_LEVEL >= HAL_LOG_ERROR) LOGGER_CALL_(HAL_LOG_ERROR, __VA_ARGS__); } while (0)
#define LOG_W(...) do { if (LOGGER_MIN_LEVEL >= HAL_LOG_WARN)  LOGGER_CALL_(HAL_LOG_WARN,  __VA_ARGS__); } while (0)
#define LOG_I(...) do { if (LOGGER_MIN_LEVEL >= HAL_LOG_INFO)  LOGGER_CALL_(HAL_LOG_INFO,  __VA_ARGS__); } while (0)
#define LOG_D(...) do { if (LOGGER_MIN_LEVEL >= HAL_LOG_DEBUG) LOGGER_CALL_(HAL_LOG_DEBUG, __VA_ARGS__); } while (0)

#ifdef __cplusplus
}
#endif
#endif
