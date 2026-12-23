#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "hal_sim.h"
#include "settings_api.h"

static hal_sim_kv_t kv;
static settings_t   s;
static int          changes;
static char         last_key[32];

static void on_change(const char *key, void *user)
{
    (void)user;
    changes++;
    snprintf(last_key, sizeof last_key, "%s", key);
}

static void fresh(void)
{
    hal_sim_kv_open(&kv, nullptr);
    settings_init(&s, &kv.kv);
    s.listener_count = 0;
    (void)settings_subscribe(&s, on_change, nullptr);
    changes = 0;
}

static settings_patch_result_t patch(const char *body, char *bad, size_t cap)
{
    return settings_api_patch(&s, body, strlen(body), 1000, bad, cap);
}

static int32_t get(const char *key)
{
    int32_t v = -12345;
    assert(settings_get(&s, key, &v));
    return v;
}

static char state[SETTINGS_API_STATE_MAX];

static json_t parsed_state(void)
{
    size_t n = settings_api_state(&s, "settings", state, sizeof state);
    assert(n > 0 && n == strlen(state));
    json_t r = json_parse(state, n);
    assert(json_present(r));
    return r;
}

static double num(json_t v)
{
    double d;
    assert(json_num(v, &d));
    return d;
}

static void test_state(void)
{
    fresh();
    json_t r = parsed_state();
    char   t[16];
    assert(json_str(json_get(r, "t"), t, sizeof t) && strcmp(t, "settings") == 0);
    assert(num(json_get(r, "proto")) == 1);
    json_t set = json_get(r, "settings"), lim = json_get(r, "limits");

    /* Every key of the table is there with its value and its limits, and the limits are the table's. */
    for (int i = 0; i < settings_key_count(); i++) {
        const char *k = settings_key_name(i);
        int32_t lo, hi, def;
        assert(settings_key_range(k, &lo, &hi, &def));
        assert(num(json_get(set, k)) == get(k));
        json_t l = json_get(lim, k);
        assert(num(json_get(l, "min")) == lo && num(json_get(l, "max")) == hi && num(json_get(l, "def")) == def);
    }
    assert(num(json_get(json_get(lim, "st.list"), "max")) == STOCKS_MAX);

    /* The watchlist is there, in order. */
    json_t list = json_get(set, "st.list");
    assert((int)json_len(list) == settings_watch_count(&s));
    char sym[16];
    assert(json_str(json_at(list, 0), sym, sizeof sym) && strcmp(sym, settings_watch_symbol(&s, 0)) == 0);

    /* No place saved: the key is absent, not an empty or made-up place. */
    assert(!json_present(json_get(set, "loc.place")));

    /* Without a type there is no "t". */
    size_t n = settings_api_state(&s, nullptr, state, sizeof state);
    assert(n > 0 && !json_present(json_get(json_parse(state, n), "t")));

    /* A buffer that is too small gives 0 and an empty string, never a cut document. */
    char small[100];
    assert(settings_api_state(&s, "settings", small, sizeof small) == 0 && small[0] == '\0');
    assert(settings_api_state(&s, "settings", state, 0) == 0);

    /* Changed values show. */
    assert(patch("{\"disp.bright\":33,\"u.temp\":2}", nullptr, 0) == SETTINGS_PATCH_OK);
    set = json_get(parsed_state(), "settings");
    assert(num(json_get(set, "disp.bright")) == 33 && num(json_get(set, "u.temp")) == 2);
}

static void test_place_in_state(void)
{
    fresh();
    place_info_t p = {};
    snprintf(p.place.name, sizeof p.place.name, "Sao \"Paulo\"");   /* a quote must come out escaped */
    snprintf(p.region, sizeof p.region, "SP");
    snprintf(p.country, sizeof p.country, "Brazil");
    snprintf(p.country_code, sizeof p.country_code, "BR");
    p.place.latitude = -23.55;
    p.place.longitude = -46.63;
    settings_set_place(&s, &p, 1);
    json_t pl = json_get(json_get(parsed_state(), "settings"), "loc.place");
    char   name[64], cc[4];
    assert(json_str(json_get(pl, "name"), name, sizeof name) && strcmp(name, "Sao \"Paulo\"") == 0);
    assert(json_str(json_get(pl, "country_code"), cc, sizeof cc) && strcmp(cc, "BR") == 0);
    assert(num(json_get(pl, "lat")) < -23.5 && num(json_get(pl, "lat")) > -23.6);

    /* The longest strings, all of them needing escapes, still fit the buffer and the protocol's 4 KB message. */
    memset(p.place.name, '"', PLACE_NAME_MAX - 1);
    p.place.name[PLACE_NAME_MAX - 1] = '\0';
    memset(p.region, '\\', PLACE_NAME_MAX - 1);
    p.region[PLACE_NAME_MAX - 1] = '\0';
    memset(p.country, '"', PLACE_NAME_MAX - 1);
    p.country[PLACE_NAME_MAX - 1] = '\0';
    p.place.latitude = 1;
    settings_set_place(&s, &p, 2);
    size_t n = settings_api_state(&s, "settings", state, sizeof state);
    assert(n > 0 && n < 4000);
    assert(json_present(json_parse(state, n)));
}

static void test_patch_applies(void)
{
    fresh();
    char bad[128];
    assert(patch("{\"disp.bright\":50,\"u.temp\":1,\"home.pc\":0}", bad, sizeof bad) == SETTINGS_PATCH_OK);
    assert(get("disp.bright") == 50 && get("u.temp") == 1 && get("home.pc") == 0 && bad[0] == '\0');
    assert(changes == 3);

    /* The same values again change nothing and notify nobody. */
    changes = 0;
    assert(patch("{\"disp.bright\":50}", nullptr, 0) == SETTINGS_PATCH_OK && changes == 0);

    /* The boundaries are allowed. */
    assert(patch("{\"disp.bright\":5,\"disp.sleep\":0,\"disp.off_to\":1439}", nullptr, 0) == SETTINGS_PATCH_OK);
    assert(get("disp.bright") == 5 && get("disp.off_to") == 1439);
    assert(patch("{\"disp.bright\":100,\"pg.hide\":31}", nullptr, 0) == SETTINGS_PATCH_OK && get("pg.hide") == 31);

    /* Whitespace and a number written as 50.0 are fine; it is still a whole number. */
    assert(patch(" { \"disp.bright\" : 60.0 } ", nullptr, 0) == SETTINGS_PATCH_OK && get("disp.bright") == 60);

    /* The list and the place go through the same door. */
    assert(patch("{\"st.list\":[\"aapl\",\"RY.TO\"],\"loc.place\":{\"name\":\"Oslo\",\"country_code\":\"no\",\"lat\":59.91,\"lon\":10.75}}", nullptr, 0) ==
           SETTINGS_PATCH_OK);
    assert(settings_watch_count(&s) == 2 && strcmp(settings_watch_symbol(&s, 0), "AAPL") == 0);
    place_info_t pl;
    assert(settings_get_place(&s, &pl) && strcmp(pl.place.name, "Oslo") == 0 && strcmp(pl.country_code, "NO") == 0);
    assert(pl.place.latitude > 59.9 && pl.place.longitude > 10.7 && pl.region[0] == '\0');

    /* An empty list is a real choice. */
    assert(patch("{\"st.list\":[]}", nullptr, 0) == SETTINGS_PATCH_OK && settings_watch_count(&s) == 0);

    /* A place's accented letters are folded to what the fonts have. */
    assert(patch("{\"loc.place\":{\"name\":\"Z\xC3\xBCrich\",\"lat\":47.37,\"lon\":8.54}}", nullptr, 0) == SETTINGS_PATCH_OK);
    assert(settings_get_place(&s, &pl) && strcmp(pl.place.name, "Zurich") == 0);
}

/* Takes a snapshot of everything a patch could change. */
typedef struct {
    int32_t      v[40];
    int          watch;
    char         first[16];
    bool         have_place;
    place_info_t place;
} snap_t;

static snap_t snap(void)
{
    snap_t o = {};
    for (int i = 0; i < settings_key_count(); i++) {
        o.v[i] = get(settings_key_name(i));
    }
    o.watch = settings_watch_count(&s);
    if (o.watch > 0) {
        snprintf(o.first, sizeof o.first, "%s", settings_watch_symbol(&s, 0));
    }
    o.have_place = settings_get_place(&s, &o.place);
    return o;
}

static bool same(const snap_t *a, const snap_t *b)
{
    return memcmp(a->v, b->v, sizeof a->v) == 0 && a->watch == b->watch && strcmp(a->first, b->first) == 0 &&
           a->have_place == b->have_place && (!a->have_place || memcmp(&a->place, &b->place, sizeof a->place) == 0);
}

/* One bad member: nothing at all changes, the good members included, and the bad ones are named. */
static void refused(const char *body, const char *want_bad)
{
    fresh();
    snap_t before = snap();
    char   bad[128];
    changes = 0;
    settings_patch_result_t r = patch(body, bad, sizeof bad);
    if (r != SETTINGS_PATCH_BAD_VALUE || strcmp(bad, want_bad) != 0) {
        printf("body %s\n  result %d bad [%s] want [%s]\n", body, (int)r, bad, want_bad);
    }
    assert(r == SETTINGS_PATCH_BAD_VALUE && strcmp(bad, want_bad) == 0);
    snap_t after = snap();
    assert(same(&before, &after) && changes == 0);
}

static void test_all_or_nothing(void)
{
    refused("{\"disp.bright\":50,\"disp.sleep\":99999}", "\"disp.sleep\"");          /* good first, bad second */
    refused("{\"disp.sleep\":99999,\"disp.bright\":50}", "\"disp.sleep\"");          /* bad first */
    refused("{\"disp.bright\":4}", "\"disp.bright\"");                                /* just under the range */
    refused("{\"disp.bright\":101}", "\"disp.bright\"");
    refused("{\"disp.bright\":80.5}", "\"disp.bright\"");                             /* not a whole number */
    refused("{\"disp.bright\":\"80\"}", "\"disp.bright\"");                           /* a string */
    refused("{\"disp.bright\":true}", "\"disp.bright\"");                             /* a flag is a number here */
    refused("{\"disp.bright\":null}", "\"disp.bright\"");
    refused("{\"disp.bright\":1e400}", "\"disp.bright\"");                            /* not finite */
    refused("{\"disp.bright\":[80]}", "\"disp.bright\"");
    refused("{\"home.pc\":2}", "\"home.pc\"");
    refused("{\"disp.bright\":50,\"nope\":1}", "\"nope\"");                           /* an unknown name */
    refused("{\"disp.bright\":50,\"nope\":1,\"u.temp\":9,\"x.y\":1}", "\"nope\",\"u.temp\",\"x.y\"");   /* all named */
    refused("{\"disp.bright\":50,\"disp.bright\":60}", "\"disp.bright\"");            /* given twice */
    refused("{\"disp.Bright\":50}", "\"disp.Bright\"");                               /* names are exact */
    refused("{\"averyveryveryverylongkeyname.that.is.too.long\":1}", "\"averyveryveryverylongkeyname.that.is.too.long\"");
    refused("{\"na\\\"me\":1}", "\"na\\\\\\\"me\"");                                  /* a quote in a name comes back escaped */
    refused("{\"disp.bright\":50,\"st.list\":\"AAPL\"}", "\"st.list\"");              /* a list must be an array */
    refused("{\"disp.bright\":50,\"st.list\":[\"AAPL\",\"AAPL\"]}", "\"st.list\"");   /* a duplicate */
    refused("{\"st.list\":[\"A B\"]}", "\"st.list\"");                                /* not a symbol */
    refused("{\"st.list\":[\"A\",\"B\",\"C\",\"D\",\"E\",\"F\",\"G\",\"H\",\"I\"]}", "\"st.list\"");   /* nine */
    refused("{\"st.list\":[1]}", "\"st.list\"");
    refused("{\"st.list\":[],\"st.list\":[]}", "\"st.list\"");
    refused("{\"disp.bright\":50,\"loc.place\":{\"name\":\"\",\"lat\":1,\"lon\":1}}", "\"loc.place\"");   /* no name */
    refused("{\"loc.place\":{\"lat\":1,\"lon\":1}}", "\"loc.place\"");
    refused("{\"loc.place\":{\"name\":\"X\",\"lat\":91,\"lon\":1}}", "\"loc.place\"");
    refused("{\"loc.place\":{\"name\":\"X\",\"lat\":1,\"lon\":-181}}", "\"loc.place\"");
    refused("{\"loc.place\":{\"name\":\"X\",\"lat\":1}}", "\"loc.place\"");                          /* no longitude */
    refused("{\"loc.place\":{\"name\":\"X\",\"lat\":\"1\",\"lon\":1}}", "\"loc.place\"");
    refused("{\"loc.place\":{\"name\":\"X\",\"lat\":1,\"lon\":1,\"country_code\":\"CAN\"}}", "\"loc.place\"");
    refused("{\"loc.place\":{\"name\":\"X\",\"lat\":1,\"lon\":1,\"country_code\":\"1A\"}}", "\"loc.place\"");
    refused("{\"loc.place\":\"Toronto\"}", "\"loc.place\"");
    refused("{\"loc.place\":{\"name\":\"0123456789012345678901234567890123456789012345678\",\"lat\":1,\"lon\":1}}", "\"loc.place\"");   /* 49 chars: not cut silently */
    refused("{\"loc.place\":{\"name\":\"\xE4\xB8\xAD\xE6\x96\x87\",\"lat\":1,\"lon\":1}}", "\"loc.place\"");   /* the fonts have no such letters: nothing is left of the name */
}

static void test_other_results(void)
{
    fresh();
    char bad[64] = "stale";
    assert(patch("{}", bad, sizeof bad) == SETTINGS_PATCH_EMPTY && bad[0] == '\0');
    assert(patch("  {  }  ", nullptr, 0) == SETTINGS_PATCH_EMPTY);
    assert(patch("", bad, sizeof bad) == SETTINGS_PATCH_BAD_JSON);
    assert(patch("[]", bad, sizeof bad) == SETTINGS_PATCH_BAD_JSON);
    assert(patch("42", bad, sizeof bad) == SETTINGS_PATCH_BAD_JSON);
    assert(patch("{\"disp.bright\":", bad, sizeof bad) == SETTINGS_PATCH_BAD_JSON);
    assert(patch("{disp.bright:50}", bad, sizeof bad) == SETTINGS_PATCH_BAD_JSON);
    assert(settings_api_patch(&s, nullptr, 0, 0, bad, sizeof bad) == SETTINGS_PATCH_BAD_JSON);
    assert(changes == 0);

    /* The list of bad names is cut to its buffer, never overrun, and stays text. */
    char tiny[12];
    assert(patch("{\"aaaaaaaa\":1,\"bbbbbbbb\":1,\"cccccccc\":1}", tiny, sizeof tiny) == SETTINGS_PATCH_BAD_VALUE);
    assert(strlen(tiny) < sizeof tiny);
    assert(patch("{\"aaaaaaaa\":1}", nullptr, 0) == SETTINGS_PATCH_BAD_VALUE);   /* and without a place to put it */
}

/* Every integer key can be set to its whole range through the patch and read back, and just outside is refused. */
static void test_every_key(void)
{
    fresh();
    for (int i = 0; i < settings_key_count(); i++) {
        const char *k = settings_key_name(i);
        int32_t lo, hi, def;
        assert(settings_key_range(k, &lo, &hi, &def));
        char body[96];
        if (strcmp(k, "pg.order") == 0) {
            continue;   /* not every value in its range is a list of pages: below */
        }
        snprintf(body, sizeof body, "{\"%s\":%d}", k, (int)hi);
        assert(patch(body, nullptr, 0) == SETTINGS_PATCH_OK && get(k) == hi);
        snprintf(body, sizeof body, "{\"%s\":%d}", k, (int)lo);
        assert(patch(body, nullptr, 0) == SETTINGS_PATCH_OK && get(k) == lo);
        snprintf(body, sizeof body, "{\"%s\":%d}", k, (int)hi + 1);
        assert(patch(body, nullptr, 0) == SETTINGS_PATCH_BAD_VALUE && get(k) == lo);
        snprintf(body, sizeof body, "{\"%s\":%d}", k, (int)lo - 1);
        assert(patch(body, nullptr, 0) == SETTINGS_PATCH_BAD_VALUE && get(k) == lo);
    }
    assert(settings_key_count() <= 64);   /* the repeated-key check keeps one bit per key */

    int32_t before = get("pg.order");
    assert(patch("{\"pg.order\":69905}", nullptr, 0) == SETTINGS_PATCH_BAD_VALUE && get("pg.order") == before);   /* 0x11111 */
    assert(patch("{\"pg.order\":4660}", nullptr, 0) == SETTINGS_PATCH_OK && get("pg.order") == 0x012534);   /* reversed, five pages: AI usage goes after Printer */
    assert(patch("{\"pg.order\":274960}", nullptr, 0) == SETTINGS_PATCH_OK && get("pg.order") == 0x453210);   /* five pages, as older editors send them */
    assert(patch("{\"pg.order\":5456,\"pg.hide\":63}", nullptr, 0) == SETTINGS_PATCH_BAD_VALUE);
    assert(patch("{\"pg.order\":5517840}", nullptr, 0) == SETTINGS_PATCH_OK && get("pg.order") == 0x543210);
}

/* There are no secrets in the state and no key that could name one. */
static void test_no_secrets(void)
{
    fresh();
    (void)parsed_state();
    for (const char *w = state; (w = strstr(w, "pass")) != nullptr; w++) {
        assert(false && "state mentions a password");
    }
    assert(strstr(state, "key\"") == nullptr && strstr(state, "token") == nullptr && strstr(state, "pair") == nullptr);
    assert(patch("{\"wifi.pass\":\"x\"}", nullptr, 0) == SETTINGS_PATCH_BAD_VALUE);
    assert(patch("{\"pair.hash\":\"x\"}", nullptr, 0) == SETTINGS_PATCH_BAD_VALUE);
}

int main(void)
{
    setvbuf(stdout, nullptr, _IONBF, 0);   /* a failed assert aborts, and buffered diagnostics would be lost */
    test_state();
    test_place_in_state();
    test_patch_applies();
    test_all_or_nothing();
    test_other_results();
    test_every_key();
    test_no_secrets();
    puts("settings_api ok");
    return 0;
}
