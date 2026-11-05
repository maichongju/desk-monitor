#include <assert.h>
#include <string.h>

#include "base/json.h"

#define P(s) json_parse(s, strlen(s))

int main(void)
{
    double d;
    char s[16];

    json_t root = P(" {\"a\": 1.5, \"b\": [10, 20, {\"c\": \"x\\\"y\"}], \"n\": null, \"neg\": -3e1, \"t\": true} ");
    assert(root.p != nullptr);

    assert(json_num(json_get(root, "a"), &d) && d == 1.5);
    assert(json_num(json_get(root, "neg"), &d) && d == -30.0);
    json_t b = json_get(root, "b");
    assert(json_len(b) == 3);
    assert(json_num(json_at(b, 1), &d) && d == 20.0);
    assert(json_str(json_get(json_at(b, 2), "c"), s, sizeof s) && strcmp(s, "x\"y") == 0);

    /* null and absent are both "no value", and a number is not a string and vice versa */
    assert(!json_present(json_get(root, "n")));
    assert(!json_num(json_get(root, "n"), &d));
    assert(!json_present(json_get(root, "missing")));
    assert(!json_num(json_get(root, "t"), &d));
    assert(!json_str(json_get(root, "a"), s, sizeof s));
    assert(!json_num(json_at(b, 3), &d));
    assert(json_len(json_get(root, "a")) == 0);

    /* a key that is a prefix of another does not match */
    assert(!json_present(json_get(root, "ne")));

    /* strings are cut to the buffer */
    char tiny[4];
    assert(json_str(P("\"abcdef\""), tiny, sizeof tiny) && strcmp(tiny, "abc") == 0);

    /* braces inside strings do not confuse the skipper */
    json_t tricky = P("{\"k\":\"}{][\",\"v\":7}");
    assert(json_num(json_get(tricky, "v"), &d) && d == 7.0);

    /* malformed or cut-off text gives an absent value and never reads past the end */
    const char *bad[] = {"", "{", "{\"a\"", "{\"a\":", "{\"a\":1", "[1,2", "{\"a\" 1}", "{a:1}", "[1,,2]", "\"open"};
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        assert(P(bad[i]).p == nullptr);
    }
    char deep[200];
    memset(deep, '[', sizeof deep);
    assert(json_parse(deep, sizeof deep).p == nullptr);
    char deep_ok[64] = "";
    for (int i = 0; i < 10; i++) {
        strcat(deep_ok, "[");
    }
    for (int i = 0; i < 10; i++) {
        strcat(deep_ok, "]");
    }
    assert(json_parse(deep_ok, strlen(deep_ok)).p != nullptr);

    /* members in order, with names and values as views; the end and bad text stop it */
    json_t obj = P("{ \"a\" : 1, \"b\":{\"x\":[1,2]}, \"c\" : \"s,}\" , \"d\":null }"), k, v;
    const char *names[] = {"a", "b", "c", "d"};
    const char *values[] = {"1", "{\"x\":[1,2]}", "\"s,}\"", "null"};
    for (size_t i = 0; i < 4; i++) {
        assert(json_member(obj, i, &k, &v));
        assert(k.n == strlen(names[i]) && memcmp(k.p, names[i], k.n) == 0);
        assert(v.n == strlen(values[i]) && memcmp(v.p, values[i], v.n) == 0);
    }
    assert(!json_member(obj, 4, &k, &v));
    assert(!json_member(P("{}"), 0, &k, &v));
    assert(!json_member(P("[1]"), 0, &k, &v) && !json_member((json_t){}, 0, &k, &v));
    assert(json_member(P("{\"a\\\"b\":1}"), 0, &k, &v) && k.n == 4);   /* an escape stays as written */
    assert(!json_member(P("{\"a\":1,}"), 1, &k, &v));                  /* a trailing comma ends it */
    assert(!json_member((json_t){.p = "{\"a\":", .n = 5}, 0, &k, &v));   /* cut off */

    /* every prefix of a good document is either absent or whole, never a crash */
    const char *doc = "{\"a\":[1,{\"b\":\"c\"}],\"d\":2}";
    for (size_t n = 0; n <= strlen(doc); n++) {
        json_t r = json_parse(doc, n);
        (void)json_get(r, "d");
        (void)json_len(json_get(r, "a"));
    }
    return 0;
}
