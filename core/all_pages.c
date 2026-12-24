#include "all_pages.h"

/* The row pictures of the content start this far down: the first row's gap ends where its tiles begin. */
constexpr int HEAD = ALL_PAGES_MARGIN - ALL_PAGES_GAP;

int all_pages_tiles(const settings_t *s, int examples, all_pages_tile_t out[ALL_PAGES_MAX])
{
    int n = 0;
    out[n++] = (all_pages_tile_t){.kind = ALL_PAGES_HOME};
    settings_page_t order[SETTINGS_PAGE_COUNT];
    settings_page_list(s, order);
    for (int i = 0; i < SETTINGS_PAGE_COUNT; i++) {
        if (!settings_page_hidden(s, order[i])) {
            out[n++] = (all_pages_tile_t){.kind = ALL_PAGES_PAGE, .index = (uint8_t)order[i]};
        }
    }
    for (int i = 0; i < examples && n < ALL_PAGES_MAX - 1; i++) {
        out[n++] = (all_pages_tile_t){.kind = ALL_PAGES_EXAMPLE, .index = (uint8_t)i};
    }
    out[n++] = (all_pages_tile_t){.kind = ALL_PAGES_SETTINGS};
    return n;
}

all_pages_grid_t all_pages_grid(int count)
{
    count = count < 0 ? 0 : count > ALL_PAGES_MAX ? ALL_PAGES_MAX : count;
    all_pages_grid_t g = {.count = count, .rows = (count + ALL_PAGES_COLUMNS - 1) / ALL_PAGES_COLUMNS,
                          .tile_h = count > 2 * ALL_PAGES_COLUMNS ? ALL_PAGES_TILE_SHORT : ALL_PAGES_TILE_TALL};
    int height = 2 * ALL_PAGES_MARGIN + g.rows * (g.tile_h + ALL_PAGES_GAP) - ALL_PAGES_GAP;
    g.height = height > ALL_PAGES_HEIGHT ? height : ALL_PAGES_HEIGHT;
    return g;
}

void all_pages_place(const all_pages_grid_t *g, int i, int *x, int *y)
{
    /* Four tiles of 301 in 1248 pixels: the gaps are 15, 14 and 15. */
    static const int X[ALL_PAGES_COLUMNS] = {16, 332, 647, 963};
    *x = X[i % ALL_PAGES_COLUMNS];
    *y = ALL_PAGES_MARGIN + i / ALL_PAGES_COLUMNS * (g->tile_h + ALL_PAGES_GAP);
}

bool all_pages_printer_dot(const printer_rec_t *p, rec_freshness_t age, const home_memory_t *memory)
{
    if (p == nullptr || age == REC_OFFLINE) {
        return false;
    }
    if (p->state == PRINTER_PAUSED) {
        return true;
    }
    return p->state == PRINTER_FAILED && (memory == nullptr || !home_failure_dismissed(memory, p));
}

bool all_pages_usage_dot(const usage_rec_t *u, uint32_t age_ms)
{
    if (u == nullptr) {
        return false;
    }
    int64_t now = usage_now(u, age_ms);
    for (int i = 0; i < USAGE_SERVICES; i++) {
        const usage_service_t *s = &u->service[i];
        if (s->have && usage_status_bad(usage_status(u, (usage_id_t)i, age_ms))) {
            return true;
        }
        if (s->have && (usage_pct(&s->session, now) >= USAGE_WARN_PCT || usage_pct(&s->week, now) >= USAGE_WARN_PCT)) {
            return true;
        }
    }
    return false;
}

all_pages_slot_t all_pages_slot(int row)
{
    return (all_pages_slot_t){.picture = (uint8_t)(row / ALL_PAGES_PER_PICTURE),
                              .y = (int16_t)(row % ALL_PAGES_PER_PICTURE * ALL_PAGES_PITCH)};
}

/* Adds the strip that shows content rows `top` to `bottom` (not included) of row picture `row`, whose first row is at
 * `from` in the picture, when any of it is on screen. */
static void add(all_pages_strip_t *out, int *n, int scroll, int row, int from, int top, int bottom)
{
    int y = top - scroll, end = bottom - scroll;
    if (y < 0) {
        from -= y;
        y = 0;
    }
    end = end > ALL_PAGES_HEIGHT ? ALL_PAGES_HEIGHT : end;
    if (end > y && *n < ALL_PAGES_STRIPS) {
        out[(*n)++] = (all_pages_strip_t){.row = (uint8_t)row, .from_y = (int16_t)from, .y = (int16_t)y, .h = (int16_t)(end - y)};
    }
}

int all_pages_strips(const all_pages_grid_t *g, int scroll, all_pages_strip_t out[ALL_PAGES_STRIPS])
{
    int most = g->height - ALL_PAGES_HEIGHT;
    scroll = scroll < 0 ? 0 : scroll > most ? most : scroll;
    int n = 0;
    add(out, &n, scroll, 0, 0, 0, HEAD);   /* the margin above: the empty gap of the first row */
    for (int row = 0; row < g->rows; row++) {
        add(out, &n, scroll, row, 0, HEAD + row * ALL_PAGES_PITCH, HEAD + (row + 1) * ALL_PAGES_PITCH);
    }
    /* The margin below, from empty gaps too; one gap is less high than the margin. */
    for (int y = HEAD + g->rows * ALL_PAGES_PITCH; y < g->height; y += ALL_PAGES_GAP) {
        int end = y + ALL_PAGES_GAP < g->height ? y + ALL_PAGES_GAP : g->height;
        add(out, &n, scroll, 0, 0, y, end);
    }
    return n;
}
