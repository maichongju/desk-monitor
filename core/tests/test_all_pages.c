#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "all_pages.h"

static settings_t settings;

static void the_tiles_follow_the_settings(void)
{
    all_pages_tile_t t[ALL_PAGES_MAX];
    settings_init(&settings, nullptr);
    int n = all_pages_tiles(&settings, 0, t);
    assert(n == SETTINGS_PAGE_COUNT + 2);
    assert(t[0].kind == ALL_PAGES_HOME && t[n - 1].kind == ALL_PAGES_SETTINGS);
    settings_page_t order[SETTINGS_PAGE_COUNT];
    settings_page_list(&settings, order);
    for (int i = 0; i < SETTINGS_PAGE_COUNT; i++) {
        assert(t[1 + i].kind == ALL_PAGES_PAGE && t[1 + i].index == order[i]);
    }

    settings_page_t swapped = order[0];
    order[0] = order[2];
    order[2] = swapped;
    assert(settings_set(&settings, "pg.order", settings_pack_pages(order), 0) == SET_OK);
    assert(settings_set(&settings, "pg.hide", 1 << SETTINGS_PAGE_WEATHER, 0) == SET_OK);
    settings_page_list(&settings, order);
    n = all_pages_tiles(&settings, 0, t);
    assert(n == SETTINGS_PAGE_COUNT + 2);   /* a hidden page keeps its tile and its place */
    for (int i = 0; i < SETTINGS_PAGE_COUNT; i++) {
        assert(t[1 + i].kind == ALL_PAGES_PAGE && t[1 + i].index == order[i]);
    }
    assert(settings_set(&settings, "pg.hide", (1 << SETTINGS_PAGE_COUNT) - 1, 0) == SET_OK);
    assert(all_pages_tiles(&settings, 0, t) == SETTINGS_PAGE_COUNT + 2);

    n = all_pages_tiles(&settings, 3, t);
    assert(n == SETTINGS_PAGE_COUNT + 5 && t[n - 2].kind == ALL_PAGES_EXAMPLE && t[n - 1].kind == ALL_PAGES_SETTINGS);
    n = all_pages_tiles(&settings, 1000, t);
    assert(n == ALL_PAGES_MAX && t[n - 1].kind == ALL_PAGES_SETTINGS);
}

static void eight_fill_the_screen(void)
{
    all_pages_grid_t g = all_pages_grid(8);
    assert(g.rows == 2 && g.tile_h == 203 && g.height == ALL_PAGES_HEIGHT);
    int x, y;
    all_pages_place(&g, 7, &x, &y);
    assert(x == 963 && y == 16 + 217 && x + ALL_PAGES_TILE_W == ALL_PAGES_WIDTH - 16 && y + g.tile_h == ALL_PAGES_HEIGHT - 16);
    g = all_pages_grid(3);
    assert(g.rows == 1 && g.tile_h == 203 && g.height == ALL_PAGES_HEIGHT);
    g = all_pages_grid(9);
    assert(g.rows == 3 && g.tile_h == 170 && g.height == 16 + 3 * 170 + 2 * 14 + 16);
    all_pages_place(&g, 8, &x, &y);
    assert(x == 16 && y == 16 + 2 * 184);   /* 68 pixels of the third row show at the start */
}

static void the_printer_dot(void)
{
    printer_rec_t p;
    printer_rec_init(&p);
    home_memory_t memory = {};
    static const printer_state_t QUIET[] = {PRINTER_STATE_UNKNOWN, PRINTER_IDLE, PRINTER_RUNNING, PRINTER_FINISHED};
    for (size_t i = 0; i < sizeof QUIET / sizeof QUIET[0]; i++) {
        p.state = QUIET[i];
        assert(!all_pages_printer_dot(&p, REC_FRESH, &memory));
    }
    p.state = PRINTER_PAUSED;
    assert(all_pages_printer_dot(&p, REC_FRESH, &memory));
    assert(!all_pages_printer_dot(&p, REC_OFFLINE, &memory));
    assert(!all_pages_printer_dot(nullptr, REC_FRESH, &memory));
    p.state = PRINTER_FAILED;
    snprintf(p.task_id, sizeof p.task_id, "1");
    snprintf(p.file, sizeof p.file, "cube");
    assert(all_pages_printer_dot(&p, REC_FRESH, nullptr));
    assert(all_pages_printer_dot(&p, REC_FRESH, &memory));
    home_dismiss_failure(&memory, &p);
    assert(!all_pages_printer_dot(&p, REC_FRESH, &memory));
    snprintf(p.task_id, sizeof p.task_id, "2");
    assert(all_pages_printer_dot(&p, REC_FRESH, &memory));
}

static void the_usage_dot(void)
{
    usage_rec_t u = {.sent_at = 1'000'000};
    assert(!all_pages_usage_dot(&u, 0) && !all_pages_usage_dot(nullptr, 0));
    u.service[USAGE_CODEX] = (usage_service_t){.have = true, .session = {true, 79, 1'000'600}, .week = {true, 50, 1'500'000}};
    assert(!all_pages_usage_dot(&u, 0));
    u.service[USAGE_CODEX].session.pct = 80;
    assert(all_pages_usage_dot(&u, 0));
    assert(!all_pages_usage_dot(&u, 601'000));   /* it has reset */
    u.service[USAGE_CODEX].session.pct = 10;
    u.service[USAGE_CODEX].week.pct = 95;
    assert(all_pages_usage_dot(&u, 0));
    u.service[USAGE_CODEX].have = false;
    assert(!all_pages_usage_dot(&u, 0));
    /* A service with numbers that has a problem or is down, while the PC is there and said so lately. */
    u.service[USAGE_CODEX] = (usage_service_t){.have = true, .session = {true, 1, 0}};
    u.linked = true;
    u.status[USAGE_CODEX] = USAGE_STATUS_OK;
    assert(!all_pages_usage_dot(&u, 0));
    u.status[USAGE_CODEX] = USAGE_STATUS_PROBLEM;
    assert(all_pages_usage_dot(&u, 0));
    assert(!all_pages_usage_dot(&u, (USAGE_STATUS_OLD_AFTER_S + 1) * 1000));
    u.linked = false;
    assert(!all_pages_usage_dot(&u, 0));
}

static void each_row_has_a_picture_of_its_own(void)
{
    for (int a = 0; a < ALL_PAGES_ROWS_MAX; a++) {
        all_pages_slot_t s = all_pages_slot(a);
        assert(s.picture < ALL_PAGES_PICTURES && s.y >= 0 && s.y + ALL_PAGES_PITCH <= ALL_PAGES_HEIGHT);
        for (int b = 0; b < a; b++) {
            all_pages_slot_t o = all_pages_slot(b);
            assert(o.picture != s.picture || o.y + ALL_PAGES_PITCH <= s.y || s.y + ALL_PAGES_PITCH <= o.y);
        }
    }
}

/* Every screen row comes from the content row that lies there, or from an empty gap when that is a margin. */
static void the_strips_make_the_screen(void)
{
    for (int count = 9; count <= ALL_PAGES_MAX; count++) {
        all_pages_grid_t g = all_pages_grid(count);
        for (int scroll = -5; scroll <= g.height - ALL_PAGES_HEIGHT + 5; scroll++) {
            all_pages_strip_t s[ALL_PAGES_STRIPS];
            int n = all_pages_strips(&g, scroll, s);
            int at = scroll < 0 ? 0 : scroll > g.height - ALL_PAGES_HEIGHT ? g.height - ALL_PAGES_HEIGHT : scroll;
            int y = 0;
            for (int i = 0; i < n; i++) {
                assert(s[i].y == y && s[i].h > 0 && s[i].row < g.rows);
                assert(s[i].from_y >= 0 && s[i].from_y + s[i].h <= ALL_PAGES_PITCH);
                for (int k = 0; k < s[i].h; k++, y++) {
                    int content = at + y, rel = content - (ALL_PAGES_MARGIN - ALL_PAGES_GAP);
                    bool margin = rel < 0 || rel >= g.rows * ALL_PAGES_PITCH;
                    if (margin) {
                        assert(s[i].from_y + k < ALL_PAGES_GAP);
                    } else {
                        assert(s[i].row == rel / ALL_PAGES_PITCH && s[i].from_y + k == rel % ALL_PAGES_PITCH);
                    }
                }
            }
            assert(y == ALL_PAGES_HEIGHT);
        }
    }
}

int main(void)
{
    the_tiles_follow_the_settings();
    eight_fill_the_screen();
    the_printer_dot();
    the_usage_dot();
    each_row_has_a_picture_of_its_own();
    the_strips_make_the_screen();
    puts("all_pages: ok");
    return 0;
}
