#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "hal_sim.h"
#include "settings.h"
#include "printer/printer_creds.h"
#include "wifi.h"

static int g_notified;
static char g_last_key[32];

static void on_change(const char *key, void *user)
{
    (void)user;
    g_notified++;
    snprintf(g_last_key, sizeof g_last_key, "%s", key);
}

/* Everything the device keeps in storage has to fit the simulator's table together. */
static void test_everything_fits(void)
{
    static hal_sim_kv_t kv;
    static settings_t s;
    static printer_creds_t c;
    hal_sim_kv_open(&kv, nullptr);
    settings_init(&s, &kv.kv);
    printer_creds_forget(&kv.kv);

    /* every setting away from its default, a place and a full watchlist */
    for (int i = 0; i < settings_key_count(); i++) {
        int32_t lo, hi, def;
        assert(settings_key_range(settings_key_name(i), &lo, &hi, &def));
        (void)settings_set(&s, settings_key_name(i), def == lo ? hi : lo, 0);
    }
    settings_set_place(&s, &(place_info_t){.place = {.name = "Toronto", .latitude = 43.7, .longitude = -79.4}}, 0);
    char names[STOCKS_MAX][STOCK_SYMBOL_MAX];
    const char *list[STOCKS_MAX];
    for (int i = 0; i < STOCKS_MAX; i++) {
        snprintf(names[i], sizeof names[i], "S%d", i);
        list[i] = names[i];
    }
    settings_set_watchlist(&s, list, STOCKS_MAX, 0);
    settings_set_zone(&s, "America/Argentina/ComodRivadavia", 0);
    assert(settings_flush(&s));

    /* the longest printer token, the pairing and the Wi-Fi network */
    c = (printer_creds_t){.set = true};
    memset(c.token, 'a', PRINTER_TOKEN_MAX);
    assert(printer_creds_save(&kv.kv, &c));
    static const char *const OTHERS[] = {"pair.hash", "pair.pc", WIFI_KEY_SSID, WIFI_KEY_PASS};
    for (size_t i = 0; i < sizeof OTHERS / sizeof OTHERS[0]; i++) {
        assert(kv.kv.set_str(kv.kv.ctx, OTHERS[i], "x"));
    }
    assert(settings_flush(&s));
    assert(kv.count + 16 <= HAL_SIM_KV_MAX);   /* room for what comes next */
}

/* Home's switches, the heat warning and the page order. */
static void test_home_and_pages(void)
{
    settings_t s;
    settings_init(&s, NULL);
    assert(s.v.home_pc_on == 1 && s.v.home_stocks_on == 1 && s.v.home_printer_on == 1 && s.v.home_plane_on == 1);
    assert(settings_pc_hot_degrees(&s) == 85);
    assert(settings_set(&s, "home.hot", 0, 0) == SET_OK && settings_pc_hot_degrees(&s) == 80);
    assert(settings_set(&s, "home.hot", 2, 0) == SET_OK && settings_pc_hot_degrees(&s) == 90);
    assert(settings_set(&s, "home.hot", 3, 0) == SET_BAD_VALUE);

    settings_page_t order[SETTINGS_PAGE_COUNT];
    static const settings_page_t DEFAULT[SETTINGS_PAGE_COUNT] = {SETTINGS_PAGE_SYSTEM,  SETTINGS_PAGE_WEATHER,
                                                                SETTINGS_PAGE_STOCKS,  SETTINGS_PAGE_PRINTER,
                                                                SETTINGS_PAGE_USAGE,      SETTINGS_PAGE_FLIGHTS};
    settings_page_list(&s, order);
    for (int i = 0; i < SETTINGS_PAGE_COUNT; i++) {
        assert(order[i] == DEFAULT[i] && !settings_page_hidden(&s, order[i]));
    }
    settings_page_t first = order[0];
    order[0] = order[5];
    order[5] = first;
    assert(settings_set(&s, "pg.order", settings_pack_pages(order), 0) == SET_OK);
    settings_page_list(&s, order);
    assert(order[0] == SETTINGS_PAGE_FLIGHTS && order[5] == SETTINGS_PAGE_SYSTEM);
    assert(s.v.home_usage_on == 1 && settings_set(&s, "home.ai", 0, 0) == SET_OK);

    int32_t kept = s.v.page_order;
    static const int32_t BAD[] = {0, 0x43211, 0x43216, 0x3210, 0x143210, 0x1453210, -1};   /* twice, unknown, short, long */
    for (size_t i = 0; i < sizeof BAD / sizeof BAD[0]; i++) {
        assert(!settings_value_ok("pg.order", BAD[i]) && settings_set(&s, "pg.order", BAD[i], 0) == SET_BAD_VALUE);
        assert(s.v.page_order == kept);
    }
    assert(settings_set(&s, "pg.hide", 1 << SETTINGS_PAGE_STOCKS, 0) == SET_OK);
    assert(settings_page_hidden(&s, SETTINGS_PAGE_STOCKS) && !settings_page_hidden(&s, SETTINGS_PAGE_WEATHER));
    assert(settings_set(&s, "pg.hide", 64, 0) == SET_BAD_VALUE);
    assert(s.v.top_bar == 1 && settings_set(&s, "pg.bar", 0, 0) == SET_OK && s.v.top_bar == 0);
    assert(settings_set(&s, "pg.bar", 2, 0) == SET_BAD_VALUE);
}

/* An order written before there was an AI usage page keeps its pages and gets the new one after Printer; its hidden
 * pages stay hidden. */
static void test_old_page_order(void)
{
    static const char PATH[] = "test_settings_order.tmp";
    static const struct {
        int32_t old, now;
    } CASES[] = {{0x43210, 0x453210}, {0x01234, 0x012534}, {0x30214, 0x530214}};
    for (size_t i = 0; i < sizeof CASES / sizeof CASES[0]; i++) {
        FILE *fp = fopen(PATH, "w");
        assert(fp != NULL);
        fprintf(fp, "pg.order=%d\npg.hide=16\n", (int)CASES[i].old);
        fclose(fp);
        static hal_sim_kv_t kv;
        static settings_t   s;
        hal_sim_kv_open(&kv, PATH);
        settings_init(&s, &kv.kv);
        assert(s.v.page_order == CASES[i].now && settings_page_hidden(&s, SETTINGS_PAGE_FLIGHTS));
        /* An older editor sends five pages. */
        assert(settings_value_ok("pg.order", CASES[i].old) && settings_set(&s, "pg.order", CASES[i].old, 0) == SET_OK);
        assert(s.v.page_order == CASES[i].now);
    }
    remove(PATH);
}

/* A saved file with a key this software does not know (an old one, or a newer version's) loads as if it were not
 * there; so does a stored value that is not allowed. */
static void test_unknown_key_in_the_file(void)
{
    static const char PATH[] = "test_settings_unknown.tmp";
    FILE *fp = fopen(PATH, "w");
    assert(fp != NULL);
    fputs("disp.bright=40\nwx.gone=7\nold.name=s:text\nhome.hot=0\npg.order=17\nnot a line\n", fp);
    assert(fclose(fp) == 0);

    static hal_sim_kv_t kv;
    static settings_t s;
    hal_sim_kv_open(&kv, PATH);
    settings_init(&s, &kv.kv);
    assert(s.v.brightness == 40 && s.v.pc_hot == 0 && s.v.page_order == 0x453210 && s.v.home_pc_on == 1);
    assert(settings_set(&s, "disp.bright", 41, 0) == SET_OK && settings_flush(&s));
    hal_sim_kv_open(&kv, PATH);
    settings_init(&s, &kv.kv);
    assert(s.v.brightness == 41 && s.v.pc_hot == 0);
    (void)remove(PATH);
}

/* A file saved by the first version still has keys that are gone. It loads, and everything else keeps its value. */
static void test_old_keys_in_the_file(void)
{
    static const char PATH[] = "test_settings_old.tmp";
    static const char *const OLD[] = {"home.layout", "home.cols", "home.wxbg", "wx.row0", "wx.row1", "wx.row2", "sys.view",
                                      "sys.c0", "sys.c1", "sys.c2", "sys.c3", "sys.t2", "sys.t3"};
    FILE *fp = fopen(PATH, "w");
    assert(fp != NULL);
    fputs("disp.bright=40\n", fp);
    for (size_t i = 0; i < sizeof OLD / sizeof OLD[0]; i++) {
        fprintf(fp, "%s=1\n", OLD[i]);
    }
    fputs("u.temp=2\nfl.radius=2\nhome.plane=0\n", fp);
    assert(fclose(fp) == 0);

    static hal_sim_kv_t kv;
    static settings_t s;
    hal_sim_kv_open(&kv, PATH);
    settings_init(&s, &kv.kv);
    assert(s.v.brightness == 40 && s.v.temp_unit == TEMP_F && s.v.fl_radius == 2 && s.v.home_plane_on == 0);
    for (size_t i = 0; i < sizeof OLD / sizeof OLD[0]; i++) {
        int32_t v;
        assert(!settings_get(&s, OLD[i], &v) && settings_set(&s, OLD[i], 0, 0) == SET_UNKNOWN_KEY);
    }
    assert(settings_set(&s, "disp.bright", 41, 0) == SET_OK && settings_flush(&s));
    hal_sim_kv_open(&kv, PATH);
    settings_init(&s, &kv.kv);
    assert(s.v.brightness == 41 && s.v.temp_unit == TEMP_F && s.v.fl_radius == 2 && s.v.home_plane_on == 0);
    (void)remove(PATH);
}

int main(void)
{
    test_home_and_pages();
    test_old_page_order();
    test_unknown_key_in_the_file();
    test_old_keys_in_the_file();
    test_everything_fits();
    hal_sim_kv_t kv;
    settings_t s;
    int32_t v;

    /* Every key fits the NVS key length limit and has a sane default inside its range. */
    for (int i = 0; i < settings_key_count(); i++) {
        const char *k = settings_key_name(i);
        int32_t lo, hi, def;
        assert(k && strlen(k) <= HAL_KV_KEY_MAX);
        assert(settings_key_range(k, &lo, &hi, &def));
        assert(lo <= def && def <= hi);
    }

    /* Defaults with an empty store. */
    hal_sim_kv_open(&kv, NULL);
    settings_init(&s, &kv.kv);
    assert(s.v.brightness == 80 && s.v.time_fmt == TIME_FMT_AUTO && s.v.temp_unit == TEMP_AUTO);

    /* The heat warning is the middle step until the user chooses; Focus starts at 25 minutes. */
    assert(s.v.pc_hot == 1 && s.v.focus_mins == 25);
    settings_t hc;
    settings_init(&hc, NULL);
    assert(settings_set(&hc, "home.hot", 2, 0) == SET_OK && hc.v.pc_hot == 2);
    assert(settings_set(&hc, "home.hot", 3, 0) == SET_BAD_VALUE && hc.v.pc_hot == 2);
    assert(settings_set(&hc, "home.hot", -1, 0) == SET_BAD_VALUE);
    assert(settings_set(&hc, "focus.mins", 45, 0) == SET_OK && settings_set(&hc, "focus.mins", 4, 0) == SET_BAD_VALUE);

    assert(s.v.auto_off == 1 && s.v.off_from == 0 && s.v.off_to == 360);
    assert(s.v.home_pc_on == 1 && s.v.bed_on == 1 && s.v.bed_from == 23 * 60 && s.v.bed_to == 7 * 60);

    /* Flights: aviation units and the middle radius step (50 nm) until the user chooses; only these choices are valid. */
    assert(s.v.fl_units == 0 && s.v.fl_radius == 1);
    settings_t fl;
    settings_init(&fl, NULL);
    assert(settings_set(&fl, "fl.units", 1, 0) == SET_OK && settings_set(&fl, "fl.radius", 2, 0) == SET_OK);
    assert(settings_set(&fl, "fl.units", 2, 0) == SET_BAD_VALUE && settings_set(&fl, "fl.radius", 3, 0) == SET_BAD_VALUE);
    assert(settings_set(&fl, "fl.radius", -1, 0) == SET_BAD_VALUE);
    assert(fl.v.fl_units == 1 && fl.v.fl_radius == 2);

    /* Validation: bad values and unknown keys change nothing. */
    assert(settings_set(&s, "disp.bright", 101, 0) == SET_BAD_VALUE);
    assert(settings_set(&s, "disp.bright", 4, 0) == SET_BAD_VALUE);
    assert(settings_set(&s, "disp.off_from", 1440, 0) == SET_BAD_VALUE);
    assert(settings_set(&s, "home.bed", 2, 0) == SET_BAD_VALUE);
    assert(settings_set(&s, "nope", 1, 0) == SET_UNKNOWN_KEY);
    assert(settings_set(&s, NULL, 1, 0) == SET_UNKNOWN_KEY);
    assert(s.v.brightness == 80 && !s.dirty);

    /* Listener fires on change only. */
    assert(settings_subscribe(&s, on_change, NULL));
    assert(settings_set(&s, "disp.bright", 50, 1000) == SET_OK);
    assert(g_notified == 1 && !strcmp(g_last_key, "disp.bright"));
    assert(settings_set(&s, "disp.bright", 50, 1100) == SET_OK);
    assert(g_notified == 1);
    assert(settings_get(&s, "disp.bright", &v) && v == 50);
    assert(!settings_get(&s, "nope", &v));

    /* Debounced write: nothing stored until the delay has passed since the first change. */
    assert(s.dirty);
    settings_tick(&s, 1000 + SETTINGS_SAVE_DELAY_MS - 1);
    assert(s.dirty && !kv.kv.get_i32(kv.kv.ctx, "disp.bright", &v));
    settings_set(&s, "u.temp", TEMP_F, 2500);   /* a second change does not push the deadline */
    settings_tick(&s, 1000 + SETTINGS_SAVE_DELAY_MS);
    assert(!s.dirty);
    assert(kv.kv.get_i32(kv.kv.ctx, "disp.bright", &v) && v == 50);
    assert(kv.kv.get_i32(kv.kv.ctx, "u.temp", &v) && v == TEMP_F);

    /* Reload from the same store. */
    settings_t s2;
    settings_init(&s2, &kv.kv);
    assert(s2.v.brightness == 50 && s2.v.temp_unit == TEMP_F);

    /* A damaged stored value falls back to that key's default only. */
    kv.kv.set_i32(kv.kv.ctx, "disp.bright", 9999);
    settings_init(&s2, &kv.kv);
    assert(s2.v.brightness == 80 && s2.v.temp_unit == TEMP_F);

    /* Persistence through a file. */
    const char *path = "test_settings_tmp.ini";
    remove(path);
    hal_sim_kv_t f;
    hal_sim_kv_open(&f, path);
    settings_init(&s, &f.kv);
    settings_set(&s, "u.temp", TEMP_F, 0);
    assert(settings_flush(&s));
    hal_sim_kv_t f2;
    hal_sim_kv_open(&f2, path);
    settings_init(&s2, &f2.kv);
    assert(s2.v.temp_unit == TEMP_F);
    remove(path);

    /* The saved place: text and coordinates survive a restart through a file; bad places are refused. */
    remove(path);
    hal_sim_kv_t p1;
    hal_sim_kv_open(&p1, path);
    settings_init(&s, &p1.kv);
    place_info_t pi;
    assert(!s.have_place && !settings_get_place(&s, &pi));
    g_notified = 0;
    assert(settings_subscribe(&s, on_change, NULL));
    place_info_t oslo = {.place = {.name = "Oslo", .latitude = 59.9139, .longitude = 10.7522}, .region = "Oslo",
                         .country = "Norway", .country_code = "NO"};
    settings_set_place(&s, &oslo, 100);
    assert(g_notified == 1 && !strcmp(g_last_key, "loc.place") && s.dirty);
    settings_set_place(&s, &oslo, 200);   /* the same place again changes nothing */
    assert(g_notified == 1);
    place_info_t bad = oslo;
    bad.place.name[0] = '\0';
    settings_set_place(&s, &bad, 300);
    bad = oslo;
    bad.place.latitude = 91;
    settings_set_place(&s, &bad, 300);
    assert(g_notified == 1 && settings_get_place(&s, &pi) && !strcmp(pi.place.name, "Oslo"));
    assert(settings_flush(&s));
    hal_sim_kv_t p2;
    hal_sim_kv_open(&p2, path);
    settings_init(&s2, &p2.kv);
    assert(settings_get_place(&s2, &pi) && !strcmp(pi.place.name, "Oslo") && !strcmp(pi.region, "Oslo"));
    assert(!strcmp(pi.country, "Norway") && !strcmp(pi.country_code, "NO"));
    assert(pi.place.latitude > 59.913 && pi.place.latitude < 59.915 && pi.place.longitude > 10.75);
    settings_set_place(&s2, &oslo, 400);   /* equal to what was stored, so no change */
    assert(!s2.dirty);
    /* a half-written place (no coordinates) is ignored, and so is the old integer-only file */
    hal_sim_kv_t p3;
    hal_sim_kv_open(&p3, NULL);
    assert(p3.kv.set_str(p3.kv.ctx, "loc.name", "Ghost"));
    settings_init(&s2, &p3.kv);
    assert(!s2.have_place);
    /* text and number keys do not mix */
    int32_t iv;
    assert(!p3.kv.get_i32(p3.kv.ctx, "loc.name", &iv));
    assert(p3.kv.set_i32(p3.kv.ctx, "loc.name", 5) && !p3.kv.get_str(p3.kv.ctx, "loc.name", pi.region, sizeof pi.region));
    char longtxt[HAL_KV_STR_MAX + 5];
    memset(longtxt, 'a', sizeof longtxt - 1);
    longtxt[sizeof longtxt - 1] = '\0';
    assert(!p3.kv.set_str(p3.kv.ctx, "x", longtxt) && !p3.kv.set_str(p3.kv.ctx, "x", "a\nb"));
    remove(path);

    /* The stocks watchlist: a starter list, then normalized, de-duplicated, capped and persisted. */
    {
        hal_sim_kv_t wkv;
        settings_t w, w2;
        hal_sim_kv_open(&wkv, NULL);
        settings_init(&w, &wkv.kv);
        assert(settings_watch_count(&w) == 5 && strcmp(settings_watch_symbol(&w, 0), "AAPL") == 0);
        assert(w.v.st_refresh == 1 && w.v.st_ext == 1);
        g_notified = 0;
        settings_subscribe(&w, on_change, nullptr);
        const char *list[] = {"nvda", "NVDA", "ry.to", "bad symbol", "brk.a", "", "x", "y", "z", "w", "v", "u"};
        settings_set_watchlist(&w, list, 12, 100);
        assert(g_notified == 1 && strcmp(g_last_key, "st.list") == 0);
        assert(settings_watch_count(&w) == 8 && strcmp(settings_watch_symbol(&w, 0), "NVDA") == 0);
        assert(strcmp(settings_watch_symbol(&w, 1), "RY.TO") == 0 && strcmp(settings_watch_symbol(&w, 2), "BRK.A") == 0);
        assert(strcmp(settings_watch_symbol(&w, 8), "") == 0);
        settings_set_watchlist(&w, list, 12, 100);
        assert(g_notified == 1);   /* same result: no notice */
        assert(settings_flush(&w));
        settings_init(&w2, &wkv.kv);
        assert(settings_watch_count(&w2) == 8 && strcmp(settings_watch_symbol(&w2, 2), "BRK.A") == 0);
        settings_set_watchlist(&w, nullptr, 0, 200);   /* an empty list is allowed and persists as empty */
        assert(settings_flush(&w));
        settings_init(&w2, &wkv.kv);
        assert(settings_watch_count(&w2) == 0);
    }

    /* No storage at all still works. */
    settings_init(&s, NULL);
    assert(settings_set(&s, "disp.bright", 20, 0) == SET_OK);
    assert(settings_flush(&s) && !s.dirty);

    /* The time zone: unknown at first, only names tz.h knows, saved and read back. */
    {
        static hal_sim_kv_t zkv;
        static settings_t z;
        hal_sim_kv_open(&zkv, nullptr);
        settings_init(&z, &zkv.kv);
        assert(settings_zone(&z)[0] == '\0');
        settings_set_zone(&z, "Nowhere/Town", 0);
        settings_set_zone(&z, nullptr, 0);
        assert(settings_zone(&z)[0] == '\0' && !z.dirty);
        settings_set_zone(&z, "Asia/Kolkata", 100);
        assert(z.dirty && settings_flush(&z));
        settings_set_zone(&z, "Asia/Kolkata", 200);
        assert(!z.dirty);   /* the same again changes nothing */
        settings_init(&z, &zkv.kv);
        assert(strcmp(settings_zone(&z), "Asia/Kolkata") == 0);
    }

    printf("test_settings: ok\n");
    return 0;
}
