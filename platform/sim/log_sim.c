#include "log_sim.h"

/* Same line layout as logger_format(), written here so the platform layer does not include core. */
static void put_line(FILE *fp, hal_log_level_t level, uint32_t ms, const char *tag, const char *msg)
{
    static const char letters[] = { 'E', 'W', 'I', 'D' };
    char c = (unsigned)level < sizeof letters ? letters[level] : '?';
    fprintf(fp, "[%6lu.%03lu] %c %s: %s\n", (unsigned long)(ms / 1000u),
            (unsigned long)(ms % 1000u), c, tag, msg);
    fflush(fp);
}

static void console_write(void *ctx, hal_log_level_t level, uint32_t ms, const char *tag,
                          const char *msg)
{
    (void)ctx;
    put_line(stdout, level, ms, tag, msg);
}

const hal_log_sink_t *hal_sim_log_console(void)
{
    static const hal_log_sink_t sink = { NULL, console_write };
    return &sink;
}

static void file_write(void *ctx, hal_log_level_t level, uint32_t ms, const char *tag,
                       const char *msg)
{
    hal_sim_log_file_t *f = ctx;
    if (f->fp) {
        put_line(f->fp, level, ms, tag, msg);
    }
}

bool hal_sim_log_file_open(hal_sim_log_file_t *f, const char *path)
{
    f->fp = path ? fopen(path, "w") : NULL;
    f->sink.ctx = f;
    f->sink.write = file_write;
    return f->fp != NULL;
}

void hal_sim_log_file_close(hal_sim_log_file_t *f)
{
    if (f->fp) {
        fclose(f->fp);
        f->fp = NULL;
    }
}
