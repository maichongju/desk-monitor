#include <assert.h>
#include <string.h>

#include "hal_sim.h"
#include "weather/weather_layout.h"

static opt_i16_t v(int x)
{
    return (opt_i16_t){.valid = true, .v = (int16_t)x};
}

int main(void)
{
    wl_layout_t l = wl_default();
    assert(wl_valid(&l));
    int start;
    assert(wl_at(&l, 0, 0, &start) == WL_HIGH_LOW && start == 0);
    assert(wl_at(&l, 0, 1, &start) == WL_HIGH_LOW && start == 0);   /* the second cell of a 2-cell block */
    assert(wl_at(&l, 0, 3, &start) == WL_SUN && start == 2);
    assert(wl_at(&l, 1, 3, &start) == WL_WIND && start == 2);
    assert(wl_at(&l, 2, 0, &start) == WL_AIR && start == 0);   /* air quality sits in the free third row */
    assert(wl_at(&l, 2, 1, &start) == WL_NONE && start == -1);

    /* widths from design.md: high/low, sun, moon, wind 2 cells; rain and UV 1 */
    assert(wl_width(WL_HIGH_LOW) == 2 && wl_width(WL_SUN) == 2 && wl_width(WL_MOON) == 2);
    assert(wl_width(WL_WIND) == 2 && wl_width(WL_RAIN) == 1 && wl_width(WL_UV) == 1 && wl_width(WL_NONE) == 0);
    assert(wl_width(WL_AIR) == 1 && strcmp(wl_name(WL_AIR), "Air quality") == 0);

    /* mockup gE: slot B2 (UV) with rain and wind on either side: only one cell is free */
    assert(wl_fits(&l, 1, 1, WL_UV) && wl_fits(&l, 1, 1, WL_RAIN));
    assert(!wl_fits(&l, 1, 1, WL_WIND) && !wl_fits(&l, 1, 1, WL_SUN) && !wl_fits(&l, 1, 1, WL_MOON));
    assert(wl_fits(&l, 1, 1, WL_NONE));

    /* mockup gF: B2 emptied, so three cells are free to its right and every block fits */
    wl_layout_t f = l;
    assert(wl_place(&f, 1, 1, WL_NONE));
    assert(wl_at(&f, 1, 1, nullptr) == WL_NONE && wl_at(&f, 1, 0, nullptr) == WL_RAIN);
    assert(wl_fits(&f, 1, 1, WL_WIND) == false);   /* wind would run into the wind block at column 2 */
    assert(wl_place(&f, 1, 2, WL_NONE));            /* clear the wind block through its first cell */
    assert(wl_fits(&f, 1, 1, WL_WIND) && wl_fits(&f, 1, 1, WL_MOON) && wl_fits(&f, 1, 3, WL_UV));
    assert(!wl_fits(&f, 1, 3, WL_WIND));            /* does not fit the last column */

    /* tapping the covered half of a block replaces that block */
    wl_layout_t r = l;
    assert(wl_place(&r, 0, 3, WL_MOON));            /* tap sun's second cell, put moon times there */
    assert(wl_at(&r, 0, 2, nullptr) == WL_MOON && wl_at(&r, 0, 3, &start) == WL_MOON && start == 2);
    assert(wl_valid(&r));

    /* replacing a 1-cell block by a 2-cell one only works when the next cell is free */
    assert(!wl_place(&r, 1, 0, WL_SUN));
    assert(wl_place(&r, 2, 0, WL_SUN) && wl_at(&r, 2, 1, nullptr) == WL_SUN);   /* replaces the 1-cell air block */

    /* a failed placement changes nothing */
    wl_layout_t keep = r;
    assert(!wl_place(&r, 1, 1, WL_WIND));
    assert(memcmp(&keep, &r, sizeof r) == 0);
    assert(!wl_fits(&r, 3, 0, WL_UV) && !wl_fits(&r, 0, 4, WL_UV) && !wl_fits(&r, 0, 0, WL_BLOCK_COUNT));

    /* validity */
    wl_layout_t bad = {};
    bad.start[0][0] = WL_WIND;
    bad.start[0][1] = WL_UV;                        /* overlaps the second cell of wind */
    assert(!wl_valid(&bad));
    bad = (wl_layout_t){};
    bad.start[0][3] = WL_SUN;                       /* runs off the edge */
    assert(!wl_valid(&bad));

    /* storage round trip, and fallback to the default when the words are damaged */
    uint16_t rows[WL_ROWS] = {wl_encode_row(&r, 0), wl_encode_row(&r, 1), wl_encode_row(&r, 2)};
    wl_layout_t back = wl_decode(rows);
    assert(memcmp(&back, &r, sizeof r) == 0);
    uint16_t junk[WL_ROWS] = {0xFFFF, 0, 0};
    wl_layout_t d = wl_default();
    wl_layout_t from_junk = wl_decode(junk);
    assert(memcmp(&from_junk, &d, sizeof d) == 0);
    uint16_t overlap[WL_ROWS] = {0x0000 | (uint16_t)(WL_WIND | (WL_UV << 4)), 0, 0};
    from_junk = wl_decode(overlap);
    assert(memcmp(&from_junk, &d, sizeof d) == 0);

    /* the settings defaults are the default layout, and a layout survives a save and load */
    hal_sim_kv_t kv;
    settings_t s;
    hal_sim_kv_open(&kv, nullptr);
    settings_init(&s, &kv.kv);
    wl_layout_t loaded = wl_load(&s);
    assert(memcmp(&loaded, &d, sizeof d) == 0);
    wl_save(&s, &r, 0);
    loaded = wl_load(&s);
    assert(memcmp(&loaded, &r, sizeof r) == 0);

    /* a damaged stored value falls back to the default */
    assert(settings_set(&s, "wx.row0", 0x000F, 0) == SET_OK);
    loaded = wl_load(&s);
    assert(memcmp(&loaded, &d, sizeof d) == 0);

    /* every placed block is visible, whatever the values */
    weather_rec_t w = {};
    assert(wl_visible(WL_HIGH_LOW, &w) && wl_visible(WL_SUN, &w) && wl_visible(WL_MOON, &w));
    assert(wl_visible(WL_RAIN, &w) && wl_visible(WL_UV, &w) && wl_visible(WL_WIND, &w) && wl_visible(WL_AIR, &w));
    assert(!wl_visible(WL_NONE, &w));
    return 0;
}
