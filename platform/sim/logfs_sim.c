#include "logfs_sim.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#ifdef _WIN32
#include <direct.h>
#endif

static const char *folder;

static void path_of(char *to, size_t cap, const char *name)
{
    snprintf(to, cap, "%s/%s", folder, name);
}

static bool fs_open(void *ctx)
{
    (void)ctx;
#ifdef _WIN32
    return _mkdir(folder) == 0 || errno == EEXIST;
#else
    return mkdir(folder, 0775) == 0 || errno == EEXIST;
#endif
}

static void fs_close(void *ctx)
{
    (void)ctx;
}

static bool fs_list(void *ctx, hal_logfs_each_t each, void *user)
{
    (void)ctx;
    DIR *dir = opendir(folder);
    if (dir == nullptr) {
        return false;
    }
    for (struct dirent *e; (e = readdir(dir)) != nullptr;) {
        char path[1024];
        struct stat st;
        path_of(path, sizeof path, e->d_name);
        if (stat(path, &st) == 0 && S_ISREG(st.st_mode)) {
            each(user, e->d_name, (uint64_t)st.st_size);
        }
    }
    closedir(dir);
    return true;
}

static bool fs_append(void *ctx, const char *name, const void *data, size_t len)
{
    (void)ctx;
    char path[1024];
    path_of(path, sizeof path, name);
    FILE *f = fopen(path, "ab");
    if (f == nullptr) {
        return false;
    }
    bool ok = fwrite(data, 1, len, f) == len;
    return fclose(f) == 0 && ok;
}

static bool fs_remove(void *ctx, const char *name)
{
    (void)ctx;
    char path[1024];
    path_of(path, sizeof path, name);
    return remove(path) == 0;
}

static bool fs_rename(void *ctx, const char *from, const char *to)
{
    (void)ctx;
    char a[1024], b[1024];
    path_of(a, sizeof a, from);
    path_of(b, sizeof b, to);
    return rename(a, b) == 0;
}

static bool fs_space(void *ctx, uint64_t *total, uint64_t *free_bytes)
{
    (void)ctx;
    *total = *free_bytes = 32ULL << 30;
    return true;
}

const hal_logfs_t *hal_sim_logfs(const char *dir)
{
    static const hal_logfs_t FS = {.open = fs_open, .close = fs_close, .list = fs_list, .append = fs_append,
                                   .remove = fs_remove, .rename = fs_rename, .space = fs_space};
    folder = dir;
    return &FS;
}

/* ---- the pretend card ---- */

#define MOCK_FILES 100

static struct {
    logfs_mock_t mode;
    struct {
        char     name[40];   /* "" for a free place */
        uint64_t size;
    } files[MOCK_FILES];
} mock;

static int mock_find(const char *name)
{
    for (int i = 0; i < MOCK_FILES; i++) {
        if (strcmp(mock.files[i].name, name) == 0) {
            return i;
        }
    }
    return -1;
}

static bool mock_open(void *ctx)
{
    (void)ctx;
    return mock.mode != LOGFS_MOCK_NONE;
}

static bool mock_list(void *ctx, hal_logfs_each_t each, void *user)
{
    (void)ctx;
    for (int i = 0; i < MOCK_FILES; i++) {
        if (mock.files[i].name[0] != '\0') {
            each(user, mock.files[i].name, mock.files[i].size);
        }
    }
    return true;
}

static bool mock_append(void *ctx, const char *name, const void *data, size_t len)
{
    (void)ctx;
    (void)data;
    int i = mock_find(name);
    if (i < 0) {
        i = mock_find("");
        if (i < 0) {
            return false;
        }
        snprintf(mock.files[i].name, sizeof mock.files[i].name, "%s", name);
        mock.files[i].size = 0;
    }
    mock.files[i].size += len;
    return true;
}

static bool mock_remove(void *ctx, const char *name)
{
    (void)ctx;
    int i = mock_find(name);
    if (i >= 0) {
        mock.files[i].name[0] = '\0';
    }
    return i >= 0;
}

static bool mock_rename(void *ctx, const char *from, const char *to)
{
    (void)ctx;
    int i = mock_find(from);
    if (i >= 0) {
        snprintf(mock.files[i].name, sizeof mock.files[i].name, "%s", to);
    }
    return i >= 0;
}

static bool mock_space(void *ctx, uint64_t *total, uint64_t *free_bytes)
{
    (void)ctx;
    *total = 31'902'400'000;
    *free_bytes = mock.mode == LOGFS_MOCK_FULL ? 0 : 31'800'000'000;
    return true;
}

const hal_logfs_t *hal_sim_logfs_mock(logfs_mock_t mode)
{
    static const hal_logfs_t FS = {.open = mock_open, .close = fs_close, .list = mock_list, .append = mock_append,
                                   .remove = mock_remove, .rename = mock_rename, .space = mock_space};
    mock = (typeof(mock)){.mode = mode};
    int      days = mode == LOGFS_MOCK_MUCH ? 71 : mode == LOGFS_MOCK_NONE ? 0 : 6;
    uint64_t each = mode == LOGFS_MOCK_MUCH ? (48ULL << 20) / 71 : (32ULL << 20) / 10 / 6;
    time_t   now = time(nullptr);
    for (int i = 0; i < days; i++) {   /* the last one is today's */
        time_t day = now - (time_t)(days - 1 - i) * 86400;
        char   date[16];
        strftime(date, sizeof date, "%Y-%m-%d", localtime(&day));
        snprintf(mock.files[i].name, sizeof mock.files[i].name, "log-%06d-%s.txt", i + 1, date);
        mock.files[i].size = each;
    }
    return &FS;
}
