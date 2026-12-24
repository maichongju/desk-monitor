#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "logsave.h"

/* A card in memory. */
enum { FILES = 64, FILE_CAP = 65536 };

typedef struct {
    char   name[LOGSAVE_NAME_MAX];
    char   data[FILE_CAP];
    size_t len;
    bool   used;
} file_t;

typedef struct {
    file_t   files[FILES];
    uint64_t free_bytes;
    bool     present, broken;
    int      opens, closes, removed;
} card_t;

static card_t card;

static file_t *find(const char *name)
{
    for (int i = 0; i < FILES; i++) {
        if (card.files[i].used && strcmp(card.files[i].name, name) == 0) {
            return &card.files[i];
        }
    }
    return nullptr;
}

static file_t *make(const char *name)
{
    for (int i = 0; i < FILES; i++) {
        if (!card.files[i].used) {
            card.files[i] = (file_t){.used = true};
            snprintf(card.files[i].name, sizeof card.files[i].name, "%s", name);
            return &card.files[i];
        }
    }
    return nullptr;
}

static bool fs_open(void *ctx)
{
    (void)ctx;
    card.opens++;
    return card.present;
}

static void fs_close(void *ctx)
{
    (void)ctx;
    card.closes++;
}

static bool fs_list(void *ctx, hal_logfs_each_t each, void *user)
{
    (void)ctx;
    for (int i = 0; i < FILES; i++) {
        if (card.files[i].used) {
            each(user, card.files[i].name, card.files[i].len);
        }
    }
    return true;
}

static bool fs_append(void *ctx, const char *name, const void *data, size_t len)
{
    (void)ctx;
    if (card.broken) {
        return false;
    }
    file_t *f = find(name);
    f = f != nullptr ? f : make(name);
    assert(f != nullptr && f->len + len < FILE_CAP);
    memcpy(f->data + f->len, data, len);
    f->len += len;
    return true;
}

static bool fs_remove(void *ctx, const char *name)
{
    (void)ctx;
    file_t *f = find(name);
    if (f == nullptr) {
        return false;
    }
    f->used = false;
    card.removed++;
    card.free_bytes += f->len;
    return true;
}

static bool fs_rename(void *ctx, const char *from, const char *to)
{
    (void)ctx;
    file_t *f = find(from);
    if (f == nullptr || find(to) != nullptr) {
        return false;
    }
    snprintf(f->name, sizeof f->name, "%s", to);
    return true;
}

static bool fs_space(void *ctx, uint64_t *total, uint64_t *free_bytes)
{
    (void)ctx;
    *total = 2'000'000;
    *free_bytes = card.free_bytes;
    return true;
}

static const hal_logfs_t FS = {.open = fs_open, .close = fs_close, .list = fs_list, .append = fs_append,
                               .remove = fs_remove, .rename = fs_rename, .space = fs_space};

static char      buffers[2][4096];
static char      kept[8 * LOGSAVE_KEEP_SLOT];
static logsave_t ls;

static void start(void)
{
    logsave_init(&ls, &(logsave_cfg_t){.fs = &FS, .lines = {buffers[0], buffers[1]}, .cap = sizeof buffers[0],
                                       .keep = kept, .keep_size = sizeof kept, .reserve = 1000});
}

static void fresh(void)
{
    memset(&card, 0, sizeof card);
    card.present = true;
    card.free_bytes = 1'000'000;
    memset(kept, 0, sizeof kept);
    start();
}

static void options(bool on, bool keep_all, bool detail, uint64_t limit)
{
    logsave_set_options(&ls, &(logsave_options_t){.on = on, .keep_all = keep_all, .detail = detail, .limit = limit});
}

static int count(void)
{
    int n = 0;
    for (int i = 0; i < FILES; i++) {
        n += card.files[i].used;
    }
    return n;
}

static size_t bytes(void)
{
    size_t n = 0;
    for (int i = 0; i < FILES; i++) {
        uint32_t seq, date;
        if (card.files[i].used && logsave_parse_name(card.files[i].name, &seq, &date)) {
            n += card.files[i].len;
        }
    }
    return n;
}

static bool has(const char *name, const char *text)
{
    file_t *f = find(name);
    if (f == nullptr) {
        return false;
    }
    f->data[f->len] = '\0';
    return strstr(f->data, text) != nullptr;
}

/* 2026-12-23 10:00:00 local */
#define DAY1 1798020000

static void test_names(void)
{
    uint32_t seq, date;
    assert(logsave_parse_name("log-000012-2026-12-23.txt", &seq, &date) && seq == 12 && date == 20261223);
    assert(logsave_parse_name("log-000001-nodate.txt", &seq, &date) && seq == 1 && date == 0);
    assert(!logsave_parse_name("log-1-2026-12-23.txt", &seq, &date));
    assert(!logsave_parse_name("log-000001-2026-12-23.txt.bak", &seq, &date));
    assert(!logsave_parse_name("log-000001-holidays.txt", &seq, &date));
    assert(!logsave_parse_name("notes.txt", &seq, &date));
}

static void test_batched(void)
{
    fresh();
    logsave_add(&ls, HAL_LOG_INFO, 100, "app: hello");
    logsave_run(&ls, 200);
    assert(count() == 0);
    logsave_run(&ls, LOGSAVE_FLUSH_MS);
    assert(has("log-000001-nodate.txt", "+0.100 I app: hello\n") && logsave_state(&ls) == LOGSAVE_SAVING);

    /* an error is written soon */
    logsave_add(&ls, HAL_LOG_ERROR, 6000, "app: bad");
    logsave_run(&ls, 6000 + LOGSAVE_URGENT_MS);
    assert(has("log-000001-nodate.txt", "E app: bad"));
}

static void test_time_names_the_file(void)
{
    fresh();
    logsave_add(&ls, HAL_LOG_INFO, 1000, "app: early");
    logsave_run(&ls, 6000);
    logsave_set_time(&ls, DAY1, 7000);
    logsave_add(&ls, HAL_LOG_INFO, 8500, "app: later");
    logsave_run(&ls, 12000);
    assert(count() == 1 && has("log-000001-2026-12-23.txt", "2026-12-23 10:00:01.500 I app: later"));
    assert(has("log-000001-2026-12-23.txt", "early"));

    /* the next day, the next file */
    logsave_set_time(&ls, DAY1 + 86400, 20000);
    logsave_add(&ls, HAL_LOG_INFO, 20000, "app: tomorrow");
    logsave_run(&ls, 25000);
    assert(count() == 2 && has("log-000002-2026-12-24.txt", "tomorrow"));

    /* after a restart, today's file goes on */
    start();
    logsave_set_time(&ls, DAY1 + 86400, 0);
    logsave_add(&ls, HAL_LOG_INFO, 100, "app: again");
    logsave_run(&ls, 6000);
    assert(count() == 2 && has("log-000002-2026-12-24.txt", "again"));

    /* and without the time a new one starts */
    start();
    logsave_add(&ls, HAL_LOG_INFO, 100, "app: no time");
    logsave_run(&ls, 6000);
    assert(count() == 3 && find("log-000003-nodate.txt") != nullptr);
}

static void fill(uint32_t *now, int lines)
{
    for (int i = 0; i < lines; i++) {
        logsave_add(&ls, HAL_LOG_INFO, *now, "app: 0123456789012345678901234567890123456789012345678901234567890123456789");
        *now += LOGSAVE_FLUSH_MS;
        logsave_run(&ls, *now);
    }
}

static void test_recycling(void)
{
    fresh();
    make("photo.jpg")->len = 500;
    make("log-notes.txt")->len = 500;
    options(true, false, false, 16 * 1024);
    logsave_set_time(&ls, DAY1, 0);
    uint32_t now = 0;
    fill(&now, 400);
    assert(card.removed > 0 && bytes() <= 16 * 1024 && bytes() > 12 * 1024);
    assert(find("photo.jpg") != nullptr && find("log-notes.txt") != nullptr);
    assert(find("log-000001-2026-12-23.txt") == nullptr);   /* the oldest went first */
    for (int i = 0; i < FILES; i++) {
        assert(!card.files[i].used || card.files[i].len <= 16 * 1024 / 8);
    }

    /* keeping everything removes nothing */
    int removed = card.removed, files = count();
    options(true, true, false, 16 * 1024);
    fill(&now, 100);
    assert(card.removed == removed && count() >= files && bytes() > 16 * 1024);
}

static void test_nearly_full(void)
{
    fresh();
    logsave_set_time(&ls, DAY1, 0);
    make("log-000001-2026-12-01.txt")->len = 600;
    card.free_bytes = 500;
    uint32_t now = 0;
    fill(&now, 1);
    assert(card.removed == 1 && logsave_state(&ls) == LOGSAVE_SAVING);   /* an old file made room */

    fresh();
    make("log-000001-2026-12-01.txt")->len = 600;
    card.free_bytes = 500;
    options(true, true, false, 1 << 20);
    now = 0;
    fill(&now, 3);
    assert(card.removed == 0 && count() == 1 && logsave_state(&ls) == LOGSAVE_FULL);
    card.free_bytes = 100000;
    now += LOGSAVE_RETRY_MS;
    fill(&now, 2);
    assert(count() == 2 && logsave_state(&ls) == LOGSAVE_SAVING);
}

static void test_card_trouble(void)
{
    /* none at the start: it is found after a restart, not looked for again */
    fresh();
    card.present = false;
    uint32_t now = 0;
    fill(&now, 100);   /* 500 s */
    assert(logsave_state(&ls) == LOGSAVE_NO_CARD && card.opens == 1 && count() == 0);

    /* one that stops working is looked for every minute */
    fresh();
    now = 0;
    fill(&now, 1);
    card.broken = true;
    fill(&now, 1);
    assert(logsave_state(&ls) == LOGSAVE_FAILED && card.closes == 1);
    card.present = false;
    fill(&now, 100);
    assert(logsave_state(&ls) == LOGSAVE_NO_CARD && card.opens <= 11);
    card.present = true;
    card.broken = false;
    now += LOGSAVE_RETRY_MS;
    fill(&now, 1);
    assert(logsave_state(&ls) == LOGSAVE_SAVING);
    logsave_info_t info;
    logsave_info(&ls, &info);
    assert(info.card && info.size == 2'000'000);
    bool noted = false;
    for (int i = 0; i < FILES; i++) {
        noted = noted || (card.files[i].used && has(card.files[i].name, "lines lost)"));
    }
    assert(noted);
}

static void test_info_and_delete(void)
{
    fresh();
    make("log-000007-2026-12-20.txt")->len = 100;
    make("log-000008-2026-12-21.txt")->len = 200;
    make("log-000009-2026-12-21.txt")->len = 300;
    make("photo.jpg")->len = 50;
    logsave_info_t info;
    logsave_info(&ls, &info);
    assert(!info.looked);

    options(false, false, false, 1 << 20);   /* told also while nothing is saved */
    logsave_run(&ls, 1000);
    logsave_info(&ls, &info);
    assert(info.looked && info.card && info.used == 600 && info.days == 2 && info.state == LOGSAVE_OFF);

    logsave_delete(&ls);
    logsave_run(&ls, 1200);
    logsave_info(&ls, &info);
    assert(info.used == 0 && info.days == 0 && count() == 1 && find("photo.jpg") != nullptr);

    /* the log goes on in a new file, with a higher number */
    options(true, false, false, 1 << 20);
    logsave_set_time(&ls, DAY1, 1300);
    logsave_add(&ls, HAL_LOG_INFO, 1300, "app: on");
    logsave_run(&ls, 7000);
    logsave_info(&ls, &info);
    assert(has("log-000010-2026-12-23.txt", "app: on") && info.used > 0 && info.days == 1);

    /* and again, with the file being written among them */
    logsave_delete(&ls);
    logsave_add(&ls, HAL_LOG_INFO, 8000, "app: more");
    logsave_run(&ls, 13000);
    assert(find("log-000010-2026-12-23.txt") == nullptr && has("log-000011-2026-12-23.txt", "app: more"));
}

static void test_options(void)
{
    fresh();
    logsave_add(&ls, HAL_LOG_DEBUG, 0, "app: detail");
    options(true, false, true, 1 << 20);
    logsave_add(&ls, HAL_LOG_DEBUG, 1, "app: wanted");
    logsave_run(&ls, 6000);
    assert(has("log-000001-nodate.txt", "D app: wanted") && !has("log-000001-nodate.txt", "detail"));

    options(false, false, false, 1 << 20);
    logsave_add(&ls, HAL_LOG_ERROR, 7000, "app: unsaved");
    logsave_run(&ls, 20000);
    assert(logsave_state(&ls) == LOGSAVE_OFF && !has("log-000001-nodate.txt", "unsaved"));
}

static void test_private(void)
{
    fresh();
    logsave_add(&ls, HAL_LOG_WARN, 0, "x: at 192.168.1.20, AA:bb:cc:01:02:03 get /v1?latitude=1.5&x=2 done");
    logsave_add(&ls, HAL_LOG_WARN, 0, "x: ssid=HomeNet");
    logsave_add(&ls, HAL_LOG_WARN, 0, "x: Password: hunter22");
    logsave_add(&ls, HAL_LOG_WARN, 0, "x: version 9.6.0");
    logsave_run(&ls, 6000);
    const char *f = "log-000001-nodate.txt";
    assert(has(f, "at <ip>, <mac> get /v1 done") && has(f, "version 9.6.0"));
    assert(!has(f, "HomeNet") && !has(f, "hunter22") && !has(f, "latitude"));
}

static void test_reset(void)
{
    fresh();
    char text[32];
    for (int i = 0; i < 12; i++) {
        snprintf(text, sizeof text, "app: line %d", i);
        logsave_add(&ls, HAL_LOG_INFO, (uint32_t)i, text);
    }
    /* a reset before anything was written */
    start();
    logsave_add(&ls, HAL_LOG_INFO, 0, "app: started");
    logsave_run(&ls, 6000);
    const char *f = "log-000001-nodate.txt";
    assert(has(f, "before the reset") && has(f, "line 4") && has(f, "line 11") && has(f, "started"));
    assert(!has(f, "line 3\n"));   /* eight slots */

    /* once written they are not written again, and what came after is kept */
    start();
    logsave_run(&ls, 6000);
    assert(has("log-000002-nodate.txt", "started") && !has("log-000002-nodate.txt", "line 11"));

    /* a torn slot is left out, garbage passes nothing */
    memset(kept, 0xA7, sizeof kept);
    start();
    logsave_run(&ls, 6000);
    assert(count() == 2);
}

static void test_flush(void)
{
    fresh();
    logsave_add(&ls, HAL_LOG_INFO, 0, "app: saved");
    logsave_flush(&ls, 10);
    assert(count() == 0 && card.opens == 0);   /* a restart does not wait for a card */
    logsave_run(&ls, 6000);
    logsave_add(&ls, HAL_LOG_INFO, 6100, "app: bye");
    logsave_flush(&ls, 6200);
    assert(has("log-000001-nodate.txt", "bye"));
}

int main(void)
{
    test_names();
    test_batched();
    test_time_names_the_file();
    test_recycling();
    test_nearly_full();
    test_card_trouble();
    test_info_and_delete();
    test_options();
    test_private();
    test_reset();
    test_flush();
    puts("logsave ok");
    return 0;
}
