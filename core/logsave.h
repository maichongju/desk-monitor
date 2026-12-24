/* The log saved to the memory card: what goes into which file, when a new file starts, which old file goes, and the
 * last lines kept across a reset. Pure C; the files are reached through hal_logfs_t.
 *
 * Lines come in from any task (logsave_add, the logger sink) and gather in memory. logsave_run(), from one low priority
 * task, writes them every few seconds, an error almost at once. Only it touches the card.
 *
 * Files: log-NNNNNN-YYYY-MM-DD.txt, "nodate" for the date until the time is known. NNNNNN counts up, so the lowest is the
 * oldest. Only files of this pattern are ever removed or renamed. */
#ifndef LOGSAVE_H
#define LOGSAVE_H

#include <stddef.h>
#include <stdint.h>

#include "hal.h"

#ifdef __cplusplus
extern "C" {
#endif

constexpr uint32_t LOGSAVE_FLUSH_MS = 5000;       /* lines wait this long at most */
constexpr uint32_t LOGSAVE_URGENT_MS = 300;       /* an error this long */
constexpr uint32_t LOGSAVE_RETRY_MS = 60000;      /* between looks for a card, or for room on it */
constexpr uint32_t LOGSAVE_SPACE_MS = 30000;      /* between looks at the free space while writing */
constexpr uint64_t LOGSAVE_PART_MAX = 1024 * 1024;   /* one file is at most this, an eighth of a smaller limit */
constexpr uint64_t LOGSAVE_PART_MIN = 1024;
constexpr size_t   LOGSAVE_NAME_MAX = 32;         /* holds every file name and its terminator */
constexpr size_t   LOGSAVE_LINE_MAX = 232;        /* a longer line is cut */
constexpr size_t   LOGSAVE_KEEP_SLOT = 128;       /* bytes of kept memory a line takes */

typedef enum {
    LOGSAVE_WAITING,   /* nothing written yet */
    LOGSAVE_OFF,
    LOGSAVE_SAVING,
    LOGSAVE_NO_CARD,
    LOGSAVE_FULL,      /* the card is nearly full */
    LOGSAVE_FAILED     /* a write did not work */
} logsave_state_t;

typedef struct {
    bool     on;
    bool     keep_all;   /* nothing is removed, and saving stops when the card is nearly full */
    bool     detail;     /* debug lines too */
    uint64_t limit;      /* bytes all log files together may take, without keep_all */
} logsave_options_t;

typedef struct {
    const hal_logfs_t *fs;
    const hal_lock_t  *lock;       /* guards the gathered lines; nullptr with one task */
    const hal_lock_t  *writer;     /* one logsave_run() or logsave_flush() at a time; nullptr with one task */
    char              *lines[2];   /* two buffers of `cap` bytes, filled in turn */
    size_t             cap;
    void              *keep;       /* memory that survives a reset, or nullptr */
    size_t             keep_size;
    uint64_t           reserve;    /* bytes of the card that stay free */
} logsave_cfg_t;

/* What the screen shows about the saved log. */
typedef struct {
    bool            looked;   /* the card has been looked for */
    bool            card;     /* there is one that can be read */
    logsave_state_t state;
    uint64_t        used;     /* bytes of all log files */
    uint32_t        days;     /* different dates among them */
    uint64_t        size, free;   /* of the card; 0 without one */
} logsave_info_t;

typedef struct {
    uint32_t seq;
    uint32_t date;   /* yyyymmdd, 0 while unknown */
    uint64_t size;
} logsave_file_t;

typedef struct {
    logsave_cfg_t     cfg;
    logsave_options_t opts;
    /* under cfg.lock */
    int      active;
    size_t   used;
    uint32_t lost;
    bool     urgent;
    uint32_t urgent_ms;
    int64_t  time_s;    /* local seconds since 1970 at time_ms, 0 unknown */
    uint32_t time_ms;
    uint32_t keep_seq;
    uint32_t keep_old;  /* the newest kept line from before the reset */
    bool           delete_wanted;
    logsave_info_t info;
    /* the writer's */
    logsave_state_t state;
    bool           open, tried, have;
    bool           had_card;   /* one that was read is looked for again; one that was not there is found after a restart */
    uint32_t       tried_ms, wrote_ms, space_ms, size_ms;
    uint64_t       size, free;
    uint8_t        days[128];   /* one bit for each date seen, by its day number modulo 1024 */
    uint64_t       total;    /* bytes of all log files */
    logsave_file_t current;
    logsave_file_t latest;   /* found at open */
} logsave_t;

/* The options start as saving on, 5 MB, no detail. Lines kept from before a reset are taken over into the buffer. */
void logsave_init(logsave_t *ls, const logsave_cfg_t *cfg);

void logsave_set_options(logsave_t *ls, const logsave_options_t *opts);

/* The wall time: local seconds since 1970 at `now_ms`, or 0 while unknown. Lines are stamped with it, and it names the
 * files. Call it now and then; it is carried forward in between. */
void logsave_set_time(logsave_t *ls, int64_t local_s, uint32_t now_ms);

/* One line, "tag: message" without a line end. Network addresses, and what follows the word ssid or password, are left
 * out. `ms` is the monotonic clock of logsave_run(). */
void logsave_add(logsave_t *ls, hal_log_level_t level, uint32_t ms, const char *text);

/* The same, as a sink of base/logger.h. */
hal_log_sink_t logsave_sink(logsave_t *ls);

/* Writes what is due. Call it a few times a second. */
void logsave_run(logsave_t *ls, uint32_t now_ms);

/* Writes what waits, before a restart. */
void logsave_flush(logsave_t *ls, uint32_t now_ms);

logsave_state_t logsave_state(const logsave_t *ls);

/* A copy of what the last logsave_run() found. Any task. */
void logsave_info(const logsave_t *ls, logsave_info_t *out);

/* Removes every log file, at the next logsave_run(); the log goes on in a new one. Any task. */
void logsave_delete(logsave_t *ls);

/* Whether a file name is one of the log's, and its number and date (yyyymmdd, 0 for "nodate"). */
[[nodiscard]] bool logsave_parse_name(const char *name, uint32_t *seq, uint32_t *date);

#ifdef __cplusplus
}
#endif
#endif
