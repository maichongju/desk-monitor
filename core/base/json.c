#include "base/json.h"

#include <stdlib.h>
#include <string.h>

static const json_t ABSENT = {};

static const char *skip_space(const char *p, const char *end)
{
    while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) {
        p++;
    }
    return p;
}

/* Returns the end of the string that starts at the quote `p`, or nullptr if it never closes. */
static const char *skip_string(const char *p, const char *end)
{
    for (p++; p < end; p++) {
        if (*p == '\\') {
            p++;
        } else if (*p == '"') {
            return p + 1;
        }
    }
    return nullptr;
}

/* Returns the end of the value that starts at `p` (which is not space), or nullptr if malformed. */
static const char *skip_value(const char *p, const char *end, size_t depth)
{
    if (p >= end || depth > JSON_MAX_DEPTH) {
        return nullptr;
    }
    if (*p == '"') {
        return skip_string(p, end);
    }
    if (*p == '{' || *p == '[') {
        const char close = *p == '{' ? '}' : ']';
        p = skip_space(p + 1, end);
        if (p < end && *p == close) {
            return p + 1;
        }
        while (p < end) {
            if (close == '}') {   /* "key" : */
                if (*p != '"' || (p = skip_string(p, end)) == nullptr) {
                    return nullptr;
                }
                p = skip_space(p, end);
                if (p >= end || *p != ':') {
                    return nullptr;
                }
                p = skip_space(p + 1, end);
            }
            if ((p = skip_value(p, end, depth + 1)) == nullptr) {
                return nullptr;
            }
            p = skip_space(p, end);
            if (p < end && *p == close) {
                return p + 1;
            }
            if (p >= end || *p != ',') {
                return nullptr;
            }
            p = skip_space(p + 1, end);
        }
        return nullptr;
    }
    const char *q = p;   /* number, true, false, null */
    while (q < end && *q != ',' && *q != '}' && *q != ']' && *q != ' ' && *q != '\n' && *q != '\r' &&
           *q != '\t') {
        q++;
    }
    return q > p ? q : nullptr;
}

static json_t make(const char *p, const char *end)
{
    return (json_t){.p = p, .n = (size_t)(end - p)};
}

json_t json_parse(const char *text, size_t len)
{
    if (text == nullptr) {
        return ABSENT;
    }
    const char *end = text + len;
    const char *p = skip_space(text, end);
    const char *e = skip_value(p, end, 0);
    return e != nullptr ? make(p, e) : ABSENT;
}

json_t json_get(json_t obj, const char *key)
{
    if (obj.p == nullptr || obj.n < 2 || obj.p[0] != '{') {
        return ABSENT;
    }
    const char *end = obj.p + obj.n;
    size_t klen = strlen(key);
    const char *p = skip_space(obj.p + 1, end);
    while (p < end && *p == '"') {
        const char *ke = skip_string(p, end);
        if (ke == nullptr) {
            break;
        }
        bool match = (size_t)(ke - p) == klen + 2 && memcmp(p + 1, key, klen) == 0;
        p = skip_space(ke, end);
        if (p >= end || *p != ':') {
            break;
        }
        p = skip_space(p + 1, end);
        const char *ve = skip_value(p, end, 1);
        if (ve == nullptr) {
            break;
        }
        if (match) {
            return make(p, ve);
        }
        p = skip_space(ve, end);
        if (p >= end || *p != ',') {
            break;
        }
        p = skip_space(p + 1, end);
    }
    return ABSENT;
}

bool json_member(json_t obj, size_t i, json_t *key, json_t *value)
{
    if (obj.p == nullptr || obj.n < 2 || obj.p[0] != '{') {
        return false;
    }
    const char *end = obj.p + obj.n;
    const char *p = skip_space(obj.p + 1, end);
    for (size_t k = 0; p < end && *p == '"'; k++) {
        const char *ke = skip_string(p, end);
        if (ke == nullptr) {
            return false;
        }
        const char *name = p + 1, *name_end = ke - 1;
        p = skip_space(ke, end);
        if (p >= end || *p != ':') {
            return false;
        }
        p = skip_space(p + 1, end);
        const char *ve = skip_value(p, end, 1);
        if (ve == nullptr) {
            return false;
        }
        if (k == i) {
            *key = make(name, name_end);
            *value = make(p, ve);
            return true;
        }
        p = skip_space(ve, end);
        if (p >= end || *p != ',') {
            return false;
        }
        p = skip_space(p + 1, end);
    }
    return false;
}

json_t json_at(json_t arr, size_t i)
{
    if (arr.p == nullptr || arr.n < 2 || arr.p[0] != '[') {
        return ABSENT;
    }
    const char *end = arr.p + arr.n;
    const char *p = skip_space(arr.p + 1, end);
    for (size_t k = 0; p < end && *p != ']'; k++) {
        const char *ve = skip_value(p, end, 1);
        if (ve == nullptr) {
            break;
        }
        if (k == i) {
            return make(p, ve);
        }
        p = skip_space(ve, end);
        if (p >= end || *p != ',') {
            break;
        }
        p = skip_space(p + 1, end);
    }
    return ABSENT;
}

size_t json_len(json_t arr)
{
    size_t n = 0;
    while (json_at(arr, n).p != nullptr) {
        n++;
    }
    return n;
}

bool json_present(json_t v)
{
    return v.p != nullptr && !(v.n == 4 && memcmp(v.p, "null", 4) == 0);
}

bool json_num(json_t v, double *out)
{
    if (!json_present(v) || v.n >= 32 || !(v.p[0] == '-' || (v.p[0] >= '0' && v.p[0] <= '9'))) {
        return false;
    }
    char buf[32];
    memcpy(buf, v.p, v.n);
    buf[v.n] = '\0';
    char *tail = nullptr;
    double d = strtod(buf, &tail);
    if (tail == buf || *tail != '\0') {
        return false;
    }
    *out = d;
    return true;
}

bool json_str(json_t v, char *out, size_t cap)
{
    if (!json_present(v) || v.p[0] != '"' || v.n < 2 || cap == 0) {
        return false;
    }
    size_t o = 0;
    for (size_t i = 1; i + 1 < v.n && o + 1 < cap; i++) {
        if (v.p[i] == '\\' && i + 2 < v.n) {
            i++;
        }
        out[o++] = v.p[i];
    }
    out[o] = '\0';
    return true;
}
