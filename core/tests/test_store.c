#include <assert.h>
#include <stdio.h>

#include "base/store.h"

typedef struct {
    int   a;
    float b;
} body_t;

static int lock_depth, lock_calls;

static void lock_fn(void *ctx)
{
    (void)ctx;
    lock_depth++;
    lock_calls++;
}

static void unlock_fn(void *ctx)
{
    (void)ctx;
    lock_depth--;
}

int main(void)
{
    store_t s;
    body_t body;
    store_init(&s, nullptr);

    /* Unbound slots refuse everything. */
    store_info_t info = {};
    body_t in = {.a = 7, .b = 1.5f};
    assert(!store_info(&s, STORE_WEATHER, 0, &info));
    assert(!store_publish(&s, STORE_WEATHER, &in, sizeof in, SRC_LIVE, 0));
    assert(!store_read(&s, STORE_WEATHER, &body, sizeof body, 0, &info));

    /* Bad binds. */
    assert(!store_bind(&s, STORE_COUNT, &body, sizeof body, 1000));
    assert(!store_bind(&s, STORE_WEATHER, nullptr, sizeof body, 1000));
    assert(!store_bind(&s, STORE_WEATHER, &body, 0, 1000));
    assert(!store_bind(&s, STORE_WEATHER, &body, sizeof body, 0));

    body_t storage = {};
    assert(store_bind(&s, STORE_WEATHER, &storage, sizeof storage, 1000));

    /* Bound but never published: loading, offline, no data, and the caller's buffer is untouched. */
    body_t out = {.a = -1, .b = -1.0f};
    assert(!store_read(&s, STORE_WEATHER, &out, sizeof out, 500, &info));
    assert(out.a == -1);
    assert(info.src == SRC_NONE && info.freshness == REC_OFFLINE && info.version == 0 && info.age_ms == 0);

    /* Publish and read back; freshness follows the age and is computed on read. */
    assert(store_publish(&s, STORE_WEATHER, &in, sizeof in, SRC_LIVE, 2000));
    assert(store_read(&s, STORE_WEATHER, &out, sizeof out, 2500, &info));
    assert(out.a == 7 && out.b == 1.5f);
    assert(info.src == SRC_LIVE && info.freshness == REC_FRESH && info.version == 1 && info.age_ms == 500);
    assert(store_info(&s, STORE_WEATHER, 3000, &info) && info.freshness == REC_STALE);
    assert(store_info(&s, STORE_WEATHER, 5001, &info) && info.freshness == REC_OFFLINE);
    /* Stale data is still readable (shown dimmed, never replaced by a blank). */
    assert(store_read(&s, STORE_WEATHER, &out, sizeof out, 5001, &info) && out.a == 7);

    /* Wrong size or source is rejected and changes nothing. */
    body_t other = {.a = 99};
    assert(!store_publish(&s, STORE_WEATHER, &other, sizeof other - 1, SRC_LIVE, 2100));
    assert(!store_publish(&s, STORE_WEATHER, &other, sizeof other, SRC_NONE, 2100));
    assert(!store_publish(&s, STORE_WEATHER, nullptr, sizeof other, SRC_LIVE, 2100));
    assert(!store_read(&s, STORE_WEATHER, &out, sizeof out - 1, 2500, &info));
    assert(store_info(&s, STORE_WEATHER, 2500, &info) && info.version == 1);
    assert(store_read(&s, STORE_WEATHER, &out, sizeof out, 2500, nullptr) && out.a == 7);

    /* The version changes on every publish, even for equal content. */
    assert(store_publish(&s, STORE_WEATHER, &in, sizeof in, SRC_LIVE, 2600));
    assert(store_info(&s, STORE_WEATHER, 2600, &info) && info.version == 2);

    /* A cached record is never fresh, then a live one replaces it. */
    body_t cached = {};
    assert(store_bind(&s, STORE_STOCKS, &cached, sizeof cached, 1000));
    body_t from_flash = {.a = 3};
    assert(store_publish(&s, STORE_STOCKS, &from_flash, sizeof from_flash, SRC_CACHED, 10));
    assert(store_info(&s, STORE_STOCKS, 10, &info));
    assert(info.src == SRC_CACHED && info.freshness == REC_STALE);
    assert(store_info(&s, STORE_STOCKS, 1011, &info) && info.freshness == REC_STALE);
    assert(store_info(&s, STORE_STOCKS, 3011, &info) && info.freshness == REC_OFFLINE);
    assert(store_publish(&s, STORE_STOCKS, &from_flash, sizeof from_flash, SRC_LIVE, 3100));
    assert(store_info(&s, STORE_STOCKS, 3100, &info));
    assert(info.src == SRC_LIVE && info.freshness == REC_FRESH);

    /* Slots do not share state. */
    assert(store_info(&s, STORE_WEATHER, 2600, &info) && info.version == 2);

    /* Clock wrap. */
    assert(store_publish(&s, STORE_WEATHER, &in, sizeof in, SRC_LIVE, 0xFFFFFF00u));
    assert(store_info(&s, STORE_WEATHER, 0x80u, &info));
    assert(info.freshness == REC_FRESH && info.age_ms == 0x180u);

    /* An unbound slot stays refused while others work. */
    assert(!store_info(&s, STORE_SYS, 0, &info));

    /* The optional lock is balanced around every access, including refused ones. */
    static const hal_lock_t lock = {.lock = lock_fn, .unlock = unlock_fn};
    store_t ls;
    store_init(&ls, &lock);
    body_t ls_body = {};
    assert(store_bind(&ls, STORE_SYS, &ls_body, sizeof ls_body, 1000));
    assert(store_publish(&ls, STORE_SYS, &in, sizeof in, SRC_LIVE, 1));
    assert(store_read(&ls, STORE_SYS, &out, sizeof out, 1, &info));
    assert(!store_read(&ls, STORE_SYS, &out, sizeof out - 1, 1, &info));
    assert(store_info(&ls, STORE_SYS, 1, &info));
    assert(lock_calls >= 4 && lock_depth == 0);

    assert(store_name(STORE_TIME)[0] != '\0' && store_name(STORE_COUNT)[0] == '?');
    for (store_id_t id = 0; id < STORE_COUNT; id++) {
        assert(store_name(id)[0] >= 'a');
    }

    printf("test_store: ok\n");
    return 0;
}
