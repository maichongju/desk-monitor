#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "hal_sim.h"
#include "settings.h"

static int g_notified;
static char g_last_key[32];

static void on_change(const char *key, void *user)
{
    (void)user;
    g_notified++;
    snprintf(g_last_key, sizeof g_last_key, "%s", key);
}

int main(void)
{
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
    assert(s.v.brightness == 80 && s.v.time_fmt == TIME_FMT_AUTO && s.v.home_layout == HOME_DETAIL);

    assert(s.v.auto_off == 1 && s.v.off_from == 0 && s.v.off_to == 360);
    assert(s.v.wx_bg == 1 && s.v.bed_on == 1 && s.v.bed_from == 23 * 60 && s.v.bed_to == 7 * 60);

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
    settings_set(&s, "home.layout", HOME_SIMPLE, 0);
    assert(settings_flush(&s));
    hal_sim_kv_t f2;
    hal_sim_kv_open(&f2, path);
    settings_init(&s2, &f2.kv);
    assert(s2.v.home_layout == HOME_SIMPLE);
    remove(path);

    /* No storage at all still works. */
    settings_init(&s, NULL);
    assert(settings_set(&s, "disp.bright", 20, 0) == SET_OK);
    assert(settings_flush(&s) && !s.dirty);

    printf("test_settings: ok\n");
    return 0;
}
