#include "settings_api.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "place/place.h"
#include "version.h"

#define KEY_LIST  "st.list"
#define KEY_PLACE "loc.place"

constexpr int    PROTO = 1;
constexpr size_t MAX_CHANGES = 64;   /* as many as `seen` has bits: at least every integer key */
constexpr size_t KEY_NAME_MAX = 24;

/* ---- writing ---- */

/* Appends to `out` while it fits; once it does not, `pos` passes `cap` and the caller reports failure. */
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

/* A string as JSON text, with the characters JSON cannot hold raw written as escapes. */
static void put_str(writer_t *w, const char *s)
{
    put(w, "\"");
    for (; *s != '\0'; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') {
            put(w, "\\%c", c);
        } else if (c < 0x20) {
            put(w, "\\u%04x", c);
        } else {
            put(w, "%c", c);
        }
    }
    put(w, "\"");
}

size_t settings_api_state(const settings_t *s, const char *type, char *out, size_t cap)
{
    writer_t w = {out, cap, 0};
    put(&w, "{");
    if (type != nullptr) {
        put(&w, "\"t\":\"%s\",", type);
    }
    put(&w, "\"proto\":%d,\"version\":\"%s\",\"settings\":{", PROTO, DASH_VERSION);
    for (int i = 0; i < settings_key_count(); i++) {
        int32_t v = 0;
        (void)settings_get(s, settings_key_name(i), &v);
        put(&w, "\"%s\":%d,", settings_key_name(i), (int)v);
    }
    put(&w, "\"" KEY_LIST "\":[");
    for (int i = 0; i < settings_watch_count(s); i++) {   /* symbols hold letters, digits . - ^ only */
        put(&w, "%s\"%s\"", i ? "," : "", settings_watch_symbol(s, i));
    }
    put(&w, "]");
    place_info_t pl;
    if (settings_get_place(s, &pl)) {
        put(&w, ",\"" KEY_PLACE "\":{\"name\":");
        put_str(&w, pl.place.name);
        put(&w, ",\"region\":");
        put_str(&w, pl.region);
        put(&w, ",\"country\":");
        put_str(&w, pl.country);
        put(&w, ",\"country_code\":");
        put_str(&w, pl.country_code);
        put(&w, ",\"lat\":%.4f,\"lon\":%.4f}", pl.place.latitude, pl.place.longitude);
    }
    put(&w, "},\"limits\":{");
    for (int i = 0; i < settings_key_count(); i++) {
        int32_t lo = 0, hi = 0, def = 0;
        (void)settings_key_range(settings_key_name(i), &lo, &hi, &def);
        put(&w, "\"%s\":{\"min\":%d,\"max\":%d,\"def\":%d},", settings_key_name(i), (int)lo, (int)hi, (int)def);
    }
    put(&w, "\"" KEY_LIST "\":{\"max\":%d}}}", STOCKS_MAX);
    if (w.pos >= cap) {
        if (cap > 0) {
            out[0] = '\0';
        }
        return 0;
    }
    return w.pos;
}

/* ---- reading ---- */

bool settings_api_read_list(json_t v, char syms[STOCKS_MAX][STOCK_SYMBOL_MAX], size_t *count)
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

/* A text field of a place: present, shorter than the buffer (not silently cut), folded to the fonts' letters. */
static bool read_text(json_t obj, const char *key, bool required, char out[PLACE_NAME_MAX])
{
    out[0] = '\0';
    json_t v = json_get(obj, key);
    if (!json_present(v)) {
        return !required;
    }
    char raw[PLACE_NAME_MAX * 2];
    if (!json_str(v, raw, sizeof raw) || strlen(raw) >= (size_t)PLACE_NAME_MAX) {
        return false;
    }
    place_fold_ascii(raw);
    snprintf(out, PLACE_NAME_MAX, "%s", raw);
    return !required || out[0] != '\0';
}

static bool read_coord(json_t obj, const char *key, double lo, double hi, double *out)
{
    return json_num(json_get(obj, key), out) && isfinite(*out) && *out >= lo && *out <= hi;
}

static bool read_place(json_t v, place_info_t *out)
{
    if (v.n == 0 || v.p[0] != '{') {
        return false;
    }
    place_info_t p = {};
    char         code[PLACE_NAME_MAX];
    if (!read_text(v, "name", true, p.place.name) || !read_text(v, "region", false, p.region) ||
        !read_text(v, "country", false, p.country) || !read_text(v, "country_code", false, code) ||
        !read_coord(v, "lat", -90, 90, &p.place.latitude) || !read_coord(v, "lon", -180, 180, &p.place.longitude)) {
        return false;
    }
    if (code[0] != '\0') {   /* ISO 3166 alpha-2: two letters, kept in capitals */
        if (strlen(code) != 2 || !((code[0] | 32) >= 'a' && (code[0] | 32) <= 'z' && (code[1] | 32) >= 'a' && (code[1] | 32) <= 'z')) {
            return false;
        }
        p.country_code[0] = (char)(code[0] & ~32);
        p.country_code[1] = (char)(code[1] & ~32);
    }
    *out = p;
    return true;
}

/* ---- patching ---- */

/* What has been checked and is ready to apply. */
typedef struct {
    int32_t      values[MAX_CHANGES];
    int          key_index[MAX_CHANGES];
    size_t       count;
    char         syms[STOCKS_MAX][STOCK_SYMBOL_MAX];
    size_t       sym_count;
    bool         have_list, have_place;
    place_info_t place;
} staged_t;

static void add_bad(writer_t *bad, const json_t key)
{
    if (bad->out == nullptr) {
        return;
    }
    char name[64];
    size_t n = key.n < sizeof name - 1 ? key.n : sizeof name - 1;
    memcpy(name, key.p, n);
    name[n] = '\0';
    put(bad, "%s", bad->pos > 0 ? "," : "");
    put_str(bad, name);
}

settings_patch_result_t settings_api_patch(settings_t *s, const char *body, size_t len, uint32_t now_ms, char *bad,
                                           size_t bad_cap)
{
    if (bad != nullptr && bad_cap > 0) {
        bad[0] = '\0';
    }
    json_t obj = json_parse(body != nullptr ? body : "", body != nullptr ? len : 0);
    if (obj.n == 0 || obj.p[0] != '{') {
        return SETTINGS_PATCH_BAD_JSON;
    }
    writer_t bad_w = {bad, bad_cap, 0};
    staged_t st = {};
    uint64_t seen = 0;   /* one bit per integer key, so a key given twice is caught */
    bool     list_seen = false, place_seen = false, ok = true;
    size_t   members = 0;

    json_t key, val;
    for (size_t i = 0; json_member(obj, i, &key, &val); i++) {
        members++;
        char name[KEY_NAME_MAX];
        bool fits = key.n < sizeof name;
        if (fits) {
            memcpy(name, key.p, key.n);
            name[key.n] = '\0';
        }
        bool good = false;
        if (fits && strcmp(name, KEY_LIST) == 0) {
            good = !list_seen && settings_api_read_list(val, st.syms, &st.sym_count);
            list_seen = true;
            st.have_list = good;
        } else if (fits && strcmp(name, KEY_PLACE) == 0) {
            good = !place_seen && read_place(val, &st.place);
            place_seen = true;
            st.have_place = good;
        } else if (fits) {
            for (int k = 0; k < settings_key_count() && k < (int)MAX_CHANGES; k++) {
                if (strcmp(settings_key_name(k), name) != 0) {
                    continue;
                }
                double d;
                good = !(seen & (1ull << k)) && json_num(val, &d) && isfinite(d) && d == floor(d) && d >= INT32_MIN &&
                       d <= INT32_MAX && settings_value_ok(name, (int32_t)d) && st.count < MAX_CHANGES;
                seen |= 1ull << k;
                if (good) {
                    st.values[st.count] = (int32_t)d;
                    st.key_index[st.count++] = k;
                }
                break;
            }
        }
        if (!good) {
            ok = false;
            add_bad(&bad_w, key);
        }
    }
    if (members == 0) {   /* json_parse already refused a malformed object, so this one is just empty */
        return SETTINGS_PATCH_EMPTY;
    }
    if (!ok) {
        return SETTINGS_PATCH_BAD_VALUE;
    }

    /* Everything checked: now it cannot fail half way. */
    for (size_t i = 0; i < st.count; i++) {
        (void)settings_set(s, settings_key_name(st.key_index[i]), st.values[i], now_ms);
    }
    if (st.have_list) {
        const char *ptrs[STOCKS_MAX];
        for (size_t i = 0; i < st.sym_count; i++) {
            ptrs[i] = st.syms[i];
        }
        settings_set_watchlist(s, ptrs, st.sym_count, now_ms);
    }
    if (st.have_place) {
        settings_set_place(s, &st.place, now_ms);
    }
    return SETTINGS_PATCH_OK;
}
