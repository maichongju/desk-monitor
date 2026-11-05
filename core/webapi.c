#include "webapi.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "base/json.h"
#include "stocks/stocks.h"
#include "version.h"

/* The one setting the page may change. Everything else in settings.c stays touch-only. */
#define KEY_LIST "st.list"

/* Appends to `out` while it fits; once it does not, `pos` passes `cap` and the caller answers 500. */
typedef struct {
    char  *out;
    size_t cap, pos;
} writer_t;

[[gnu::format(printf, 2, 3)]] static void put(writer_t *w, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(w->pos < w->cap ? w->out + w->pos : nullptr, w->pos < w->cap ? w->cap - w->pos : 0, fmt, ap);
    va_end(ap);
    w->pos += n > 0 ? (size_t)n : 0;
}

static int reply_error(char *out, size_t cap, int status, const char *code)
{
    snprintf(out, cap, "{\"error\":\"%s\"}", code);
    return status;
}

static int reply_state(const settings_t *s, char *out, size_t cap)
{
    writer_t w = {out, cap, 0};
    put(&w, "{\"proto\":%d,\"version\":\"%s\",\"settings\":{\"" KEY_LIST "\":[", WEBAPI_PROTO, DASH_VERSION);
    for (int i = 0; i < settings_watch_count(s); i++) {   /* symbols hold letters, digits . - ^ only, so they need no escaping */
        put(&w, "%s\"%s\"", i ? "," : "", settings_watch_symbol(s, i));
    }
    put(&w, "]},\"limits\":{\"" KEY_LIST "\":{\"max\":%d}}}", STOCKS_MAX);
    if (w.pos >= cap) {
        return reply_error(out, cap, 500, "too_large");
    }
    return 200;
}

/* A watchlist: an array of valid, distinct symbols, at most STOCKS_MAX. Strict on purpose: the page
 * is told about a mistake instead of having symbols dropped without a word. */
static bool read_list(json_t v, char syms[STOCKS_MAX][STOCK_SYMBOL_MAX], size_t *count)
{
    if (v.n == 0 || v.p[0] != '[') {
        return false;
    }
    size_t n = json_len(v);
    if (n > (size_t)STOCKS_MAX) {
        return false;
    }
    for (size_t i = 0; i < n; i++) {
        char raw[64];
        if (!json_str(json_at(v, i), raw, sizeof raw) || strlen(raw) >= (size_t)STOCK_SYMBOL_MAX || !stocks_symbol_normalize(raw)) {
            return false;
        }
        for (size_t k = 0; k < i; k++) {
            if (strcmp(syms[k], raw) == 0) {
                return false;
            }
        }
        strcpy(syms[i], raw);
    }
    *count = n;
    return true;
}

static int patch_settings(settings_t *s, const char *body, size_t body_len, uint32_t now_ms, char *out, size_t cap)
{
    json_t obj = json_parse(body ? body : "", body ? body_len : 0);
    if (obj.n == 0 || obj.p[0] != '{') {
        return reply_error(out, cap, 400, "bad_json");
    }
    json_t list = json_get(obj, KEY_LIST);
    if (!json_present(list)) {   /* any other key is not exposed, so a body without the list has nothing to do */
        return reply_error(out, cap, 400, "no_settings");
    }
    char   syms[STOCKS_MAX][STOCK_SYMBOL_MAX];
    size_t count = 0;
    if (!read_list(list, syms, &count)) {
        snprintf(out, cap, "{\"error\":\"bad_value\",\"keys\":[\"" KEY_LIST "\"]}");
        return 400;
    }
    const char *ptrs[STOCKS_MAX];
    for (size_t i = 0; i < count; i++) {
        ptrs[i] = syms[i];
    }
    settings_set_watchlist(s, ptrs, count, now_ms);
    return reply_state(s, out, cap);
}

int webapi_handle(settings_t *s, const char *method, const char *path, const char *body, size_t body_len,
                  uint32_t now_ms, char *out, size_t cap)
{
    if (cap < WEBAPI_REPLY_MAX) {
        if (cap > 0) {
            out[0] = '\0';
        }
        return 500;
    }
    size_t path_len = strcspn(path, "?");
    bool   state = path_len == strlen("/api/state") && strncmp(path, "/api/state", path_len) == 0;
    bool   patch = path_len == strlen("/api/settings") && strncmp(path, "/api/settings", path_len) == 0;
    if (!state && !patch) {
        return reply_error(out, cap, 404, "not_found");
    }
    if (state) {
        return strcmp(method, "GET") == 0 ? reply_state(s, out, cap) : reply_error(out, cap, 405, "method_not_allowed");
    }
    return strcmp(method, "PATCH") == 0 ? patch_settings(s, body, body_len, now_ms, out, cap)
                                        : reply_error(out, cap, 405, "method_not_allowed");
}
