/* A small read-only JSON reader: a value is a view into the caller's text, nothing is copied or
 * allocated, and a missing or malformed part gives an empty view instead of an error, so a caller
 * can read what it needs and treat anything absent as "no value". The text is not validated as a
 * whole. Pure C. */
#ifndef JSON_H
#define JSON_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *p;   /* first character of the value, nullptr when absent */
    size_t      n;
} json_t;

constexpr size_t JSON_MAX_DEPTH = 16;

/* The one value in `text`, with surrounding space removed. */
json_t json_parse(const char *text, size_t len);

/* Member of an object, or an absent value. */
json_t json_get(json_t obj, const char *key);

/* Member `i` of an object, in text order: `*key` is the member's name without quotes (escapes are not resolved, so
 * compare the view's bytes) and `*value` its value. False when there is no such member or the text is malformed
 * before it. Lets a caller refuse names it does not know instead of silently ignoring them. */
[[nodiscard]] bool json_member(json_t obj, size_t i, json_t *key, json_t *value);

/* Element `i` of an array, or an absent value. */
json_t json_at(json_t arr, size_t i);

/* Number of elements of an array, 0 for anything else. */
size_t json_len(json_t arr);

[[nodiscard]] bool json_present(json_t v);   /* false for absent and for null */

/* Reads a number. False for absent, null and non-numbers; `out` is then untouched. */
[[nodiscard]] bool json_num(json_t v, double *out);

/* Copies a string without quotes, resolving only \" \ \/ (other escapes are kept as the letter after
 * the backslash), cut to `cap - 1` characters. False for absent, null and non-strings. */
[[nodiscard]] bool json_str(json_t v, char *out, size_t cap);

#ifdef __cplusplus
}
#endif
#endif
