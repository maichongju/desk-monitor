#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "hal_sim.h"
#include "webapi.h"

static settings_t s;
static char       reply[WEBAPI_REPLY_MAX];
static int        changes;

static void on_change(const char *key, void *user)
{
    (void)key;
    (void)user;
    changes++;
}

static int call(const char *method, const char *path, const char *body)
{
    return webapi_handle(&s, method, path, body, body ? strlen(body) : 0, 1000, reply, sizeof reply);
}

static bool has(const char *text)
{
    return strstr(reply, text) != nullptr;
}

static void fresh(void)
{
    static hal_sim_kv_t kv;
    hal_sim_kv_open(&kv, nullptr);
    settings_init(&s, &kv.kv);
    changes = 0;
    s.listener_count = 0;
    settings_subscribe(&s, on_change, nullptr);
}

static void test_state(void)
{
    fresh();
    assert(call("GET", "/api/state", nullptr) == 200);
    assert(has("\"proto\":1") && has("\"version\":\"") && has("\"settings\":{\"st.list\":[\"AAPL\""));
    assert(has("\"limits\":{\"st.list\":{\"max\":8}}"));
    assert(call("GET", "/api/state?x=1", nullptr) == 200);   /* a query string is ignored */
    assert(!has("st.refresh") && !has("st.ext") && !has("disp.bright"));   /* the watchlist is all that is exposed */
}

static void test_routes(void)
{
    fresh();
    assert(call("GET", "/api/nothing", nullptr) == 404 && has("not_found"));
    assert(call("GET", "/api/settings", nullptr) == 405);
    assert(call("PATCH", "/api/state", "{}") == 405);
    assert(call("DELETE", "/api/state", nullptr) == 405);
}

static void test_patch_applies(void)
{
    fresh();
    assert(call("PATCH", "/api/settings", "{\"st.list\":[\"aapl\",\"ry.to\"]}") == 200);
    assert(settings_watch_count(&s) == 2 && strcmp(settings_watch_symbol(&s, 0), "AAPL") == 0
           && strcmp(settings_watch_symbol(&s, 1), "RY.TO") == 0);
    assert(has("\"st.list\":[\"AAPL\",\"RY.TO\"]"));   /* the reply is the new state */
    assert(changes == 1);

    assert(call("PATCH", "/api/settings", "{\"st.list\":[\"AAPL\",\"RY.TO\"]}") == 200 && changes == 1);   /* no change, no notice */
    assert(call("PATCH", "/api/settings", "{\"st.list\":[]}") == 200 && settings_watch_count(&s) == 0);
    assert(has("\"st.list\":[]"));
}

static void test_bad_lists(void)
{
    fresh();
    int n = settings_watch_count(&s);
    char first[STOCK_SYMBOL_MAX];
    strcpy(first, settings_watch_symbol(&s, 0));

    assert(call("PATCH", "/api/settings", "{\"st.list\":[\"AAPL\",\"bad symbol\"]}") == 400);
    assert(has("bad_value") && has("\"keys\":[\"st.list\"]"));
    assert(call("PATCH", "/api/settings", "{\"st.list\":\"AAPL\"}") == 400);
    assert(call("PATCH", "/api/settings", "{\"st.list\":[\"AAPL\",\"aapl\"]}") == 400);   /* duplicate */
    assert(call("PATCH", "/api/settings", "{\"st.list\":[\"A\",\"B\",\"C\",\"D\",\"E\",\"F\",\"G\",\"H\",\"I\"]}") == 400);   /* nine */
    assert(call("PATCH", "/api/settings", "{\"st.list\":[\"ABCDEFGHIJKLMNOP\"]}") == 400);   /* too long, not cut */
    assert(call("PATCH", "/api/settings", "{\"st.list\":[7]}") == 400);
    assert(settings_watch_count(&s) == n && strcmp(settings_watch_symbol(&s, 0), first) == 0 && changes == 0);   /* nothing changed */
}

static void test_bad_bodies(void)
{
    fresh();
    assert(call("PATCH", "/api/settings", nullptr) == 400 && has("bad_json"));
    assert(call("PATCH", "/api/settings", "") == 400 && has("bad_json"));
    assert(call("PATCH", "/api/settings", "[1,2]") == 400 && has("bad_json"));
    assert(call("PATCH", "/api/settings", "{}") == 400 && has("no_settings"));
    /* Settings the page does not expose are refused, not applied. */
    assert(call("PATCH", "/api/settings", "{\"disp.bright\":50}") == 400 && has("no_settings"));
    assert(call("PATCH", "/api/settings", "{\"st.refresh\":15,\"st.ext\":0}") == 400 && has("no_settings"));
    int32_t v;
    assert(settings_get(&s, "disp.bright", &v) && v == 80);
    assert(settings_get(&s, "st.refresh", &v) && v == 1 && settings_get(&s, "st.ext", &v) && v == 1);
    /* Next to a good list they are ignored. */
    assert(call("PATCH", "/api/settings", "{\"disp.bright\":50,\"st.list\":[\"MSFT\"]}") == 200);
    assert(settings_get(&s, "disp.bright", &v) && v == 80 && settings_watch_count(&s) == 1);
}

static void test_reply_buffer(void)
{
    fresh();
    char small[16];
    assert(webapi_handle(&s, "GET", "/api/state", nullptr, 0, 0, small, sizeof small) == 500);
    /* The longest state still fits. */
    assert(call("PATCH", "/api/settings",
                "{\"st.list\":[\"AAAAAAAAAAA\",\"BBBBBBBBBBB\",\"CCCCCCCCCCC\",\"DDDDDDDDDDD\",\"EEEEEEEEEEE\","
                "\"FFFFFFFFFFF\",\"GGGGGGGGGGG\",\"HHHHHHHHHHH\"]}") == 200);
    assert(call("GET", "/api/state", nullptr) == 200 && strlen(reply) < WEBAPI_REPLY_MAX);
}

int main(void)
{
    test_state();
    test_routes();
    test_patch_applies();
    test_bad_lists();
    test_bad_bodies();
    test_reply_buffer();
    puts("test_webapi: ok");
    return 0;
}
