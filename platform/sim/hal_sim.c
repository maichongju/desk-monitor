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

static bool kv_get(void *ctx, const char *key, int32_t *out)
{
    hal_sim_entry_t *e = find(ctx, key);
    if (!e || e->is_str) {
        return false;
    }
    *out = e->value;
    return true;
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
    hal_sim_entry_t *e = entry_for(s, key);
    if (!e) {
        return false;
    }
    e->value = value;
    e->is_str = false;
    s->dirty = true;
    return true;
}

static bool kv_get_str(void *ctx, const char *key, char *out, size_t cap)
{
    hal_sim_entry_t *e = find(ctx, key);
    if (!e || !e->is_str || cap == 0) {
        return false;
    }
    snprintf(out, cap, "%s", e->str);
    return true;
}

static bool kv_set_str(void *ctx, const char *key, const char *value)
{
    hal_sim_kv_t *s = ctx;
    if (!value || strlen(value) >= HAL_KV_STR_MAX || strpbrk(value, "\r\n")) {
        return false;
    }
    hal_sim_entry_t *e = entry_for(s, key);
    if (!e) {
        return false;
    }
    snprintf(e->str, sizeof e->str, "%s", value);
    e->is_str = true;
    s->dirty = true;
    return true;
}

static bool kv_commit(void *ctx)
{
    hal_sim_kv_t *s = ctx;
    if (s->path[0] == '\0') {
        s->dirty = false;
        return true;
    }
    FILE *fp = fopen(s->path, "w");
    if (!fp) {
        return false;
    }
    for (int i = 0; i < s->count; i++) {
        if (s->entries[i].is_str) {
            fprintf(fp, "%s=s:%s\n", s->entries[i].key, s->entries[i].str);
        } else {
            fprintf(fp, "%s=%ld\n", s->entries[i].key, (long)s->entries[i].value);
        }
    }
    bool ok = fclose(fp) == 0;
    if (ok) {
        s->dirty = false;
    }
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
