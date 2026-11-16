#include "base/logger.h"

#include <stdio.h>
#include <string.h>

typedef struct {
    char            tag[LOGGER_TAG_MAX + 1];
    hal_log_level_t level;
} tag_level_t;

static struct {
    uint32_t        (*now_ms)(void);
    hal_log_level_t level;
    hal_log_sink_t  sinks[LOGGER_MAX_SINKS];
    int             sink_count;
    tag_level_t     tags[LOGGER_MAX_TAGS];
    int             tag_count;
} g = { .level = HAL_LOG_INFO };

static const hal_lock_t *g_lock;   /* outlives logger_reset(): it belongs to the platform, not to a test's settings */

void logger_set_lock(const hal_lock_t *lock) { g_lock = lock; }

void logger_set_clock(uint32_t (*now_ms)(void)) { g.now_ms = now_ms; }

void logger_set_level(hal_log_level_t level) { g.level = level; }

bool logger_set_tag_level(const char *tag, hal_log_level_t level)
{
    if (!tag) {
        return false;
    }
    for (int i = 0; i < g.tag_count; i++) {
        if (strncmp(g.tags[i].tag, tag, LOGGER_TAG_MAX) == 0) {
            g.tags[i].level = level;
            return true;
        }
    }
    if (g.tag_count >= LOGGER_MAX_TAGS) {
        return false;
    }
    tag_level_t *t = &g.tags[g.tag_count++];
    strncpy(t->tag, tag, LOGGER_TAG_MAX);
    t->tag[LOGGER_TAG_MAX] = '\0';
    t->level = level;
    return true;
}

bool logger_add_sink(const hal_log_sink_t *sink)
{
    if (!sink || !sink->write || g.sink_count >= LOGGER_MAX_SINKS) {
        return false;
    }
    g.sinks[g.sink_count++] = *sink;
    return true;
}

void logger_clear_sinks(void) { g.sink_count = 0; }

void logger_reset(void)
{
    memset(&g, 0, sizeof g);
    g.level = HAL_LOG_INFO;
}

static hal_log_level_t level_for(const char *tag)
{
    for (int i = 0; i < g.tag_count; i++) {
        if (strncmp(g.tags[i].tag, tag, LOGGER_TAG_MAX) == 0) {
            return g.tags[i].level;
        }
    }
    return g.level;
}

static void emit(hal_log_level_t level, const char *tag, const char *file, int line,
                 const char *fmt, va_list ap)
{
    if (!tag) {
        tag = "?";
    }
    char msg[LOGGER_LINE_MAX];   /* formatted before the lock is taken, so a slow sink is the only thing inside it */
    if (g.sink_count == 0 || level > level_for(tag)) {
        return;
    }

    int n = 0;
    if (file) {
        const char *base = file;
        for (const char *c = file; *c; c++) {
            if (*c == '/' || *c == '\\') {
                base = c + 1;
            }
        }
        n = snprintf(msg, sizeof msg, "%s:%d ", base, line);
        if (n < 0 || (size_t)n >= sizeof msg) {
            n = 0;
        }
    }
    int m = vsnprintf(msg + n, sizeof msg - (size_t)n, fmt, ap);
    if (m < 0) {
        strcpy(msg, "(format error)");
        n = (int)strlen(msg);
    } else if ((size_t)(n + m) >= sizeof msg) {
        strcpy(msg + sizeof msg - 4, "...");
        n = (int)sizeof msg - 1;
    } else {
        n += m;
    }
    while (n > 0 && (msg[n - 1] == '\n' || msg[n - 1] == '\r')) {
        msg[--n] = '\0';
    }

    uint32_t ms = g.now_ms ? g.now_ms() : 0;
    if (g_lock != nullptr) {
        g_lock->lock(g_lock->ctx);
    }
    for (int i = 0; i < g.sink_count; i++) {
        g.sinks[i].write(g.sinks[i].ctx, level, ms, tag, msg);
    }
    if (g_lock != nullptr) {
        g_lock->unlock(g_lock->ctx);
    }
}

void logger_vwrite(hal_log_level_t level, const char *tag, const char *fmt, va_list ap)
{
    emit(level, tag, NULL, 0, fmt, ap);
}

void logger_write(hal_log_level_t level, const char *tag, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    emit(level, tag, NULL, 0, fmt, ap);
    va_end(ap);
}

void logger_write_at(hal_log_level_t level, const char *tag, const char *file, int line,
                     const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    emit(level, tag, file, line, fmt, ap);
    va_end(ap);
}

void logger_format(char *buf, size_t n, hal_log_level_t level, uint32_t ms, const char *tag,
                     const char *msg)
{
    static const char letters[] = { 'E', 'W', 'I', 'D' };
    char c = (unsigned)level < sizeof letters ? letters[level] : '?';
    snprintf(buf, n, "[%6lu.%03lu] %c %s: %s", (unsigned long)(ms / 1000u),
             (unsigned long)(ms % 1000u), c, tag, msg);
}
