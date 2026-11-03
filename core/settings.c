#include "settings.h"

#include <stddef.h>
#include <string.h>

typedef struct {
    const char *key;      /* at most HAL_KV_KEY_MAX characters */
    size_t      offset;
    int32_t     min, max, def;
} key_def_t;

#define KEY(name, field, lo, hi, d) { name, offsetof(settings_values_t, field), lo, hi, d }

/* Defaults are starting values; sleep_s and brightness are tuned on the real device. */
static const key_def_t keys[] = {
    KEY("disp.bright", brightness,  5, 100, 80),
    KEY("disp.sleep",  sleep_s,     0, 3600, 300),
    KEY("time.fmt",    time_fmt,    TIME_FMT_AUTO, TIME_FMT_12H, TIME_FMT_AUTO),
    KEY("u.temp",      temp_unit,   TEMP_AUTO, TEMP_F, TEMP_AUTO),
    KEY("u.wind",      wind_unit,   WIND_AUTO, WIND_MPH, WIND_AUTO),
    KEY("home.layout", home_layout, HOME_DETAIL, HOME_SIMPLE, HOME_DETAIL),
    /* Defaults are wl_default(): high and low, sun times / rain, UV, wind / empty. */
    KEY("wx.row0",     wx_row0,     0, 0xFFFF, 0x0201),
    KEY("wx.row1",     wx_row1,     0, 0xFFFF, 0x0654),
    KEY("wx.row2",     wx_row2,     0, 0xFFFF, 0x0000),
    /* Stored only for now: the display schedule and bedside screen arrive with M7. */
    KEY("disp.autooff", auto_off,   0, 1, 1),
    KEY("disp.off_from", off_from,  0, 1439, 0),
    KEY("disp.off_to", off_to,      0, 1439, 360),
    KEY("home.wxbg",   wx_bg,       0, 1, 1),
    KEY("home.bed",    bed_on,      0, 1, 1),
    KEY("home.bed_from", bed_from,  0, 1439, 1380),
    KEY("home.bed_to", bed_to,      0, 1439, 420),
    KEY("loc.auto",    loc_auto,    0, 1, 1),
};
#define KEY_COUNT ((int)(sizeof keys / sizeof keys[0]))

static const key_def_t *find(const char *key)
{
    if (!key) {
        return NULL;
    }
    for (int i = 0; i < KEY_COUNT; i++) {
        if (strcmp(keys[i].key, key) == 0) {
            return &keys[i];
        }
    }
    return NULL;
}

static int32_t *slot(settings_t *s, const key_def_t *k)
{
    return (int32_t *)((char *)&s->v + k->offset);
}

void settings_init(settings_t *s, const hal_kv_t *kv)
{
    memset(s, 0, sizeof *s);
    s->kv = kv;
    for (int i = 0; i < KEY_COUNT; i++) {
        const key_def_t *k = &keys[i];
        int32_t v = k->def;
        if (kv && kv->get_i32) {
            int32_t stored;
            if (kv->get_i32(kv->ctx, k->key, &stored) && stored >= k->min && stored <= k->max) {
                v = stored;
            }
        }
        *slot(s, k) = v;
    }
}

set_result_t settings_set(settings_t *s, const char *key, int32_t value, uint32_t now_ms)
{
    const key_def_t *k = find(key);
    if (!k) {
        return SET_UNKNOWN_KEY;
    }
    if (value < k->min || value > k->max) {
        return SET_BAD_VALUE;
    }
    int32_t *p = slot(s, k);
    if (*p == value) {
        return SET_OK;
    }
    *p = value;
    if (!s->dirty) {
        s->dirty = true;
        s->dirty_since_ms = now_ms;
    }
    for (int i = 0; i < s->listener_count; i++) {
        s->listeners[i].fn(k->key, s->listeners[i].user);
    }
    return SET_OK;
}

bool settings_get(const settings_t *s, const char *key, int32_t *out)
{
    const key_def_t *k = find(key);
    if (!k) {
        return false;
    }
    *out = *(const int32_t *)((const char *)&s->v + k->offset);
    return true;
}

bool settings_subscribe(settings_t *s, settings_listener_t fn, void *user)
{
    if (!fn || s->listener_count >= SETTINGS_MAX_LISTENERS) {
        return false;
    }
    s->listeners[s->listener_count].fn = fn;
    s->listeners[s->listener_count].user = user;
    s->listener_count++;
    return true;
}

bool settings_flush(settings_t *s)
{
    if (!s->dirty) {
        return true;
    }
    if (!s->kv || !s->kv->set_i32 || !s->kv->commit) {
        s->dirty = false;
        return true;
    }
    bool ok = true;
    for (int i = 0; i < KEY_COUNT; i++) {
        ok = s->kv->set_i32(s->kv->ctx, keys[i].key, *slot(s, &keys[i])) && ok;
    }
    ok = s->kv->commit(s->kv->ctx) && ok;
    if (ok) {
        s->dirty = false;
    }
    return ok;
}

void settings_tick(settings_t *s, uint32_t now_ms)
{
    if (s->dirty && (uint32_t)(now_ms - s->dirty_since_ms) >= SETTINGS_SAVE_DELAY_MS) {
        if (!settings_flush(s)) {
            s->dirty_since_ms = now_ms;   /* retry after another delay */
        }
    }
}

int settings_key_count(void)
{
    return KEY_COUNT;
}

const char *settings_key_name(int index)
{
    return (index >= 0 && index < KEY_COUNT) ? keys[index].key : NULL;
}

bool settings_key_range(const char *key, int32_t *min, int32_t *max, int32_t *def)
{
    const key_def_t *k = find(key);
    if (!k) {
        return false;
    }
    *min = k->min;
    *max = k->max;
    *def = k->def;
    return true;
}
