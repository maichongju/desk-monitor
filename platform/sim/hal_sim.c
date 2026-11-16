#include "hal_sim.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static hal_sim_entry_t *find(hal_sim_kv_t *s, const char *key)
{
    for (int i = 0; i < s->count; i++) {
        if (strcmp(s->entries[i].key, key) == 0) {
            return &s->entries[i];
        }
    }
    return NULL;
}

static void kv_take(const hal_sim_kv_t *s)
{
    if (s->lock != NULL) {
        s->lock->lock(s->lock->ctx);
    }
}

static void kv_give(const hal_sim_kv_t *s)
{
    if (s->lock != NULL) {
        s->lock->unlock(s->lock->ctx);
    }
}

static bool kv_get(void *ctx, const char *key, int32_t *out)
{
    kv_take(ctx);
    hal_sim_entry_t *e = find(ctx, key);
    bool ok = e && !e->is_str;
    if (ok) {
        *out = e->value;
    }
    kv_give(ctx);
    return ok;
}

/* The entry for `key`, created when missing; nullptr for a bad key or a full table. */
static hal_sim_entry_t *entry_for(hal_sim_kv_t *s, const char *key)
{
    if (!key || strlen(key) > HAL_KV_KEY_MAX || key[0] == '\0') {
        return NULL;
    }
    hal_sim_entry_t *e = find(s, key);
    if (!e) {
        if (s->count >= HAL_SIM_KV_MAX) {
            return NULL;
        }
        e = &s->entries[s->count++];
        memset(e, 0, sizeof *e);
        strcpy(e->key, key);
    }
    return e;
}

static bool kv_set(void *ctx, const char *key, int32_t value)
{
    hal_sim_kv_t *s = ctx;
    kv_take(s);
    hal_sim_entry_t *e = entry_for(s, key);
    if (e) {
        e->value = value;
        e->is_str = false;
        s->dirty = true;
    }
    kv_give(s);
    return e != NULL;
}

static bool kv_get_str(void *ctx, const char *key, char *out, size_t cap)
{
    kv_take(ctx);
    hal_sim_entry_t *e = find(ctx, key);
    bool ok = e && e->is_str && cap != 0;
    if (ok) {
        snprintf(out, cap, "%s", e->str);
    }
    kv_give(ctx);
    return ok;
}

static bool kv_set_str(void *ctx, const char *key, const char *value)
{
    hal_sim_kv_t *s = ctx;
    if (!value || strlen(value) >= HAL_KV_STR_MAX || strpbrk(value, "\r\n")) {
        return false;
    }
    kv_take(s);
    hal_sim_entry_t *e = entry_for(s, key);
    if (e) {
        snprintf(e->str, sizeof e->str, "%s", value);
        e->is_str = true;
        s->dirty = true;
    }
    kv_give(s);
    return e != NULL;
}

static bool kv_commit(void *ctx)
{
    hal_sim_kv_t *s = ctx;
    kv_take(s);
    bool ok = false;
    FILE *fp = NULL;
    if (s->path[0] == '\0') {
        s->dirty = false;
        kv_give(s);
        return true;
    }
    fp = fopen(s->path, "w");
    if (!fp) {
        kv_give(s);
        return false;
    }
    for (int i = 0; i < s->count; i++) {
        if (s->entries[i].is_str) {
            fprintf(fp, "%s=s:%s\n", s->entries[i].key, s->entries[i].str);
        } else {
            fprintf(fp, "%s=%ld\n", s->entries[i].key, (long)s->entries[i].value);
        }
    }
    ok = fclose(fp) == 0;
    if (ok) {
        s->dirty = false;
    }
    kv_give(s);
    return ok;
}

void hal_sim_kv_open(hal_sim_kv_t *s, const char *path)
{
    memset(s, 0, sizeof *s);
    s->kv.ctx = s;
    s->kv.get_i32 = kv_get;
    s->kv.set_i32 = kv_set;
    s->kv.get_str = kv_get_str;
    s->kv.set_str = kv_set_str;
    s->kv.commit = kv_commit;
    if (!path) {
        return;
    }
    snprintf(s->path, sizeof s->path, "%s", path);
    FILE *fp = fopen(path, "r");
    if (!fp) {
        return;
    }
    char line[160];
    while (fgets(line, sizeof line, fp)) {
        char *eq = strchr(line, '=');
        if (!eq) {
            continue;
        }
        *eq = '\0';
        if (eq[1] == 's' && eq[2] == ':') {
            eq[3 + strcspn(eq + 3, "\r\n")] = '\0';
            (void)kv_set_str(s, line, eq + 3);
            continue;
        }
        char *end = NULL;
        long v = strtol(eq + 1, &end, 10);
        if (end == eq + 1) {
            continue;
        }
        kv_set(s, line, (int32_t)v);
    }
    fclose(fp);
    s->dirty = false;
}
