#define LOG_TAG "mod"

#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "base/logger.h"
#include "log_sim.h"

typedef struct {
    int             count;
    hal_log_level_t level;
    uint32_t        ms;
    char            tag[32];
    char            msg[LOGGER_LINE_MAX];
} capture_t;

static void capture_write(void *ctx, hal_log_level_t level, uint32_t ms, const char *tag,
                          const char *msg)
{
    capture_t *c = ctx;
    c->count++;
    c->level = level;
    c->ms = ms;
    snprintf(c->tag, sizeof c->tag, "%s", tag);
    snprintf(c->msg, sizeof c->msg, "%s", msg);
}

static uint32_t fake_now = 12345;
static uint32_t clock_cb(void) { return fake_now; }

int main(void)
{
    capture_t a = {0}, b = {0};
    hal_log_sink_t sa = { &a, capture_write };
    hal_log_sink_t sb = { &b, capture_write };

    /* No sink: logging is a harmless no-op. */
    logger_reset();
    logger_write(HAL_LOG_ERROR, "t", "nobody listens %d", 1);

    /* Default level INFO drops debug, keeps info; both sinks get the line with clock and tag. */
    assert(logger_add_sink(&sa) && logger_add_sink(&sb));
    logger_set_clock(clock_cb);
    logger_write(HAL_LOG_DEBUG, "net", "hidden");
    assert(a.count == 0 && b.count == 0);
    logger_write(HAL_LOG_INFO, "net", "joined %s ch %d", "home", 6);
    assert(a.count == 1 && b.count == 1);
    assert(a.level == HAL_LOG_INFO && a.ms == 12345 && !strcmp(a.tag, "net"));
    assert(!strcmp(a.msg, "joined home ch 6") && !strcmp(b.msg, a.msg));

    /* Macros use the file's LOG_TAG. */
    LOG_I("tagged %d", 7);
    assert(a.count == 2 && !strcmp(a.tag, "mod") && !strcmp(a.msg, "tagged 7"));
    LOG_D("hidden");
    assert(a.count == 2);

    /* Call site is prepended by logger_write_at, directory part dropped. */
    logger_write_at(HAL_LOG_ERROR, "net", "src/net/wifi.c", 42, "down %d", 3);
    assert(!strcmp(a.msg, "wifi.c:42 down 3"));
    logger_write_at(HAL_LOG_ERROR, "net", "C:\\x\\wifi.c", 7, "x");
    assert(!strcmp(a.msg, "wifi.c:7 x"));
    a.count = 1;   /* back to the count the checks below expect */

    /* Global level, and a trailing newline is stripped. */
    logger_set_level(HAL_LOG_ERROR);
    logger_write(HAL_LOG_WARN, "net", "dropped");
    assert(a.count == 1);
    logger_write(HAL_LOG_ERROR, "net", "boom\n");
    assert(a.count == 2 && !strcmp(a.msg, "boom"));

    /* Per-tag override works both ways. */
    assert(logger_set_tag_level("wx", HAL_LOG_DEBUG));
    logger_write(HAL_LOG_DEBUG, "wx", "loud tag");
    assert(a.count == 3 && !strcmp(a.tag, "wx"));
    logger_set_level(HAL_LOG_DEBUG);
    assert(logger_set_tag_level("wx", HAL_LOG_ERROR));
    logger_write(HAL_LOG_INFO, "wx", "quiet tag");
    assert(a.count == 3);
    logger_write(HAL_LOG_INFO, "other", "global applies");
    assert(a.count == 4);

    /* Table limits. */
    hal_log_sink_t extra = { &a, capture_write };
    assert(logger_add_sink(&extra) && logger_add_sink(&extra));
    assert(!logger_add_sink(&extra));
    assert(!logger_add_sink(NULL));
    logger_clear_sinks();
    assert(logger_add_sink(&sa));
    char tag[8];
    for (int i = 0; i < LOGGER_MAX_TAGS - 1; i++) {   /* "wx" already uses one slot */
        snprintf(tag, sizeof tag, "t%d", i);
        assert(logger_set_tag_level(tag, HAL_LOG_INFO));
    }
    assert(!logger_set_tag_level("full", HAL_LOG_INFO));

    /* Over-long messages are cut with an ellipsis, never overflow. */
    char big[400];
    memset(big, 'x', sizeof big - 1);
    big[sizeof big - 1] = '\0';
    logger_write(HAL_LOG_INFO, "big", "%s", big);
    assert(strlen(a.msg) == LOGGER_LINE_MAX - 1);
    assert(!strcmp(a.msg + LOGGER_LINE_MAX - 4, "..."));

    /* Standard line layout. */
    char line[64];
    logger_format(line, sizeof line, HAL_LOG_WARN, 12345, "net", "hi");
    assert(!strcmp(line, "[    12.345] W net: hi"));

    /* File sink: one line per call, truncated on open. */
    hal_sim_log_file_t f;
    assert(hal_sim_log_file_open(&f, "test_logger.tmp.log"));
    logger_reset();
    logger_set_clock(clock_cb);
    assert(logger_add_sink(&f.sink));
    logger_write(HAL_LOG_INFO, "file", "one");
    logger_write(HAL_LOG_ERROR, "file", "two");
    hal_sim_log_file_close(&f);
    FILE *fp = fopen("test_logger.tmp.log", "r");
    assert(fp);
    char l1[64], l2[64];
    assert(fgets(l1, sizeof l1, fp) && fgets(l2, sizeof l2, fp));
    fclose(fp);
    assert(!strcmp(l1, "[    12.345] I file: one\n"));
    assert(!strcmp(l2, "[    12.345] E file: two\n"));
    remove("test_logger.tmp.log");

    /* A file that cannot open leaves an inert sink. */
    assert(!hal_sim_log_file_open(&f, "no_such_dir/x.log"));
    f.sink.write(f.sink.ctx, HAL_LOG_INFO, 0, "t", "ignored");

    printf("test_logger: all passed\n");
    return 0;
}
