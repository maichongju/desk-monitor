#include "weather/weather_layout.h"


int wl_width(wl_block_t b)
{
    switch (b) {
    case WL_HIGH_LOW:
    case WL_SUN:
    case WL_MOON:
    case WL_WIND:
        return 2;
    case WL_RAIN:
    case WL_UV:
    case WL_AIR:
        return 1;
    default:
        return 0;
    }
}

const char *wl_name(wl_block_t b)
{
    switch (b) {
    case WL_HIGH_LOW: return "High and low";
    case WL_SUN:      return "Sun times";
    case WL_MOON:     return "Moon times";
    case WL_RAIN:     return "Rain chance";
    case WL_UV:       return "UV";
    case WL_WIND:     return "Wind";
    case WL_AIR:      return "Air quality";
    default:          return "Empty";
    }
}

wl_layout_t wl_default(void)
{
    wl_layout_t l = {};
    l.start[0][0] = WL_HIGH_LOW;
    l.start[0][2] = WL_SUN;
    l.start[1][0] = WL_RAIN;
    l.start[1][1] = WL_UV;
    l.start[1][2] = WL_WIND;
    l.start[2][0] = WL_AIR;
    return l;
}

bool wl_valid(const wl_layout_t *l)
{
    for (int r = 0; r < WL_ROWS; r++) {
        int free_from = 0;   /* first column not covered by an earlier block */
        for (int c = 0; c < WL_COLS; c++) {
            wl_block_t b = l->start[r][c];
            if (b == WL_NONE) {
                continue;
            }
            int w = wl_width(b);
            if (w == 0 || c < free_from || c + w > WL_COLS) {
                return false;
            }
            free_from = c + w;
        }
    }
    return true;
}

wl_block_t wl_at(const wl_layout_t *l, int row, int col, int *start_col)
{
    if (start_col != nullptr) {
        *start_col = -1;
    }
    if (row < 0 || row >= WL_ROWS || col < 0 || col >= WL_COLS) {
        return WL_NONE;
    }
    for (int c = col; c >= 0; c--) {
        wl_block_t b = l->start[row][c];
        if (b != WL_NONE) {
            if (c + wl_width(b) > col) {
                if (start_col != nullptr) {
                    *start_col = c;
                }
                return b;
            }
            break;
        }
    }
    return WL_NONE;
}

/* Where a block put in the slot would start: the start of the block covering the cell, or the cell. */
static int slot_start(const wl_layout_t *l, int row, int col, int *old_start)
{
    wl_block_t cur = wl_at(l, row, col, old_start);
    return cur != WL_NONE ? *old_start : col;
}

bool wl_fits(const wl_layout_t *l, int row, int col, wl_block_t b)
{
    if (row < 0 || row >= WL_ROWS || col < 0 || col >= WL_COLS || b >= WL_BLOCK_COUNT) {
        return false;
    }
    if (b == WL_NONE) {
        return true;
    }
    int old_start;
    int start = slot_start(l, row, col, &old_start);
    int w = wl_width(b);
    if (start + w > WL_COLS) {
        return false;
    }
    wl_layout_t without = *l;
    if (wl_at(l, row, col, &old_start) != WL_NONE) {
        without.start[row][old_start] = WL_NONE;
    }
    for (int c = start; c < start + w; c++) {
        if (wl_at(&without, row, c, nullptr) != WL_NONE) {
            return false;
        }
    }
    return true;
}

bool wl_place(wl_layout_t *l, int row, int col, wl_block_t b)
{
    if (!wl_fits(l, row, col, b)) {
        return false;
    }
    int old_start;
    int start = slot_start(l, row, col, &old_start);
    if (wl_at(l, row, col, &old_start) != WL_NONE) {
        l->start[row][old_start] = WL_NONE;
    }
    if (b != WL_NONE) {
        l->start[row][start] = b;
    }
    return true;
}

bool wl_visible(wl_block_t b, const weather_rec_t *w)
{
    (void)w;
    return b != WL_NONE;
}

uint16_t wl_encode_row(const wl_layout_t *l, int row)
{
    uint16_t word = 0;
    for (int c = 0; c < WL_COLS; c++) {
        word |= (uint16_t)((l->start[row][c] & 0xF) << (4 * c));
    }
    return word;
}

wl_layout_t wl_decode(const uint16_t rows[WL_ROWS])
{
    wl_layout_t l = {};
    for (int r = 0; r < WL_ROWS; r++) {
        for (int c = 0; c < WL_COLS; c++) {
            unsigned id = (rows[r] >> (4 * c)) & 0xF;
            if (id >= WL_BLOCK_COUNT) {
                return wl_default();
            }
            l.start[r][c] = (wl_block_t)id;
        }
    }
    return wl_valid(&l) ? l : wl_default();
}

wl_layout_t wl_load(const settings_t *s)
{
    uint16_t rows[WL_ROWS] = {(uint16_t)s->v.wx_row0, (uint16_t)s->v.wx_row1, (uint16_t)s->v.wx_row2};
    return wl_decode(rows);
}

void wl_save(settings_t *s, const wl_layout_t *l, uint32_t now_ms)
{
    static const char *const KEYS[WL_ROWS] = {"wx.row0", "wx.row1", "wx.row2"};
    for (int r = 0; r < WL_ROWS; r++) {
        (void)settings_set(s, KEYS[r], wl_encode_row(l, r), now_ms);
    }
}
