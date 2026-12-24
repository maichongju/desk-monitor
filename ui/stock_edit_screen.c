/* "Edit stocks": a tile for every stock with arrows to move it and a cross to remove it. A removed row stays, with Undo,
 * until the screen is left. Every change is saved at once. */
#include "stocks_blocks.h"

#include <stdio.h>
#include <string.h>

#include "controls.h"
#include "stocks/stock_edit.h"
#include "text.h"

/* A row, measured from its top left corner. */
constexpr int NUMBER_X = 23;
constexpr int NUMBER_Y = 51;
constexpr int NAME_X = 59;
constexpr int SYMBOL_Y = 38;
constexpr int NAME_Y = 66;
constexpr int BUTTON_END = 15;       /* from the last button to the right side */
constexpr int BUTTON_STEP = 66;      /* from one button to the next */
constexpr int BUTTONS_W = 3 * BUTTON_STEP + BUTTON_END;

constexpr int ROWS = 4;              /* in a column; a longer list takes two */

typedef enum : uint8_t { ACT_UP, ACT_DOWN, ACT_REMOVE, ACT_UNDO } act_t;

/* What stands in a cell; it is built again only when this changes. */
typedef struct {
    enum : uint8_t { CELL_EMPTY, CELL_ROW, CELL_ADD } kind;
    bool             up, down;
    stock_edit_row_t row;
} cell_t;

static struct {
    stocks_canvas_t *c;
    stock_edit_t     list;
    cell_t           cell[STOCKS_MAX];
    lv_obj_t        *box[STOCKS_MAX];
    int              cells;
} es;

static layout_rect_t place(int i)
{
    layout_rect_t column = GRID_PAGE;
    if (es.cells > ROWS) {
        column = stocks_cell((layout_rect_t){GRID_PAGE.x, GRID_PAGE.y, GRID_PAGE.w - (GRID_GAP - GRID_TILE_GAP), GRID_PAGE.h}, i / ROWS, 2, false);
        column.x += i / ROWS * (GRID_GAP - GRID_TILE_GAP);
    }
    return stocks_cell(column, i % ROWS, ROWS, true);
}

static void save(void)
{
    const char *symbols[STOCKS_MAX];
    int n = stock_edit_list(&es.list, symbols);
    settings_set_watchlist(es.c->settings, symbols, (size_t)n, lv_tick_get());
}

static void update(void);

static void button_clicked(lv_event_t *e)
{
    int code = (int)(intptr_t)lv_event_get_user_data(e), row = code / 4;
    switch ((act_t)(code % 4)) {
    case ACT_UP:     stock_edit_move(&es.list, row, -1); break;
    case ACT_DOWN:   stock_edit_move(&es.list, row, 1); break;
    case ACT_REMOVE: stock_edit_remove(&es.list, row, true); break;
    case ACT_UNDO:   stock_edit_remove(&es.list, row, false); break;
    }
    save();
    update();
}

static void add_button(int row, act_t act, controls_look_t look, int icon, const char *text, int from_right, bool on)
{
    lv_obj_t *button = controls_button(es.box[row], look, icon, text);
    lv_obj_align(button, LV_ALIGN_RIGHT_MID, -from_right, 0);
    if (on) {
        lv_obj_add_event_cb(button, button_clicked, LV_EVENT_CLICKED, (void *)(intptr_t)(row * 4 + act));
    } else {
        controls_button_disable(button);
    }
}

static void build_row(int i, const cell_t *cell)
{
    lv_obj_t *box = es.box[i];
    char words[STOCK_SYMBOL_MAX + 12];
    if (cell->row.removed) {
        snprintf(words, sizeof words, "%s removed", cell->row.symbol);
        text_place(text_create(box, STYLE_BODY, STYLE_QUIET, words), NUMBER_X, NUMBER_Y, LV_TEXT_ALIGN_LEFT);
        add_button(i, ACT_UNDO, CONTROLS_NORMAL, CONTROLS_NO_ICON, "Undo", BUTTON_END, true);
        return;
    }
    snprintf(words, sizeof words, "%d", i + 1);
    text_place(text_create(box, STYLE_BODY, STYLE_QUIET, words), NUMBER_X, NUMBER_Y, LV_TEXT_ALIGN_LEFT);
    bool named = cell->row.name[0] != '\0';
    text_place(text_create(box, STYLE_BODY, STYLE_TEXT, cell->row.symbol), NAME_X, named ? SYMBOL_Y : NUMBER_Y, LV_TEXT_ALIGN_LEFT);
    lv_obj_t *name = text_create(box, STYLE_LABEL, STYLE_QUIET, cell->row.name);
    text_place(name, NAME_X, NAME_Y, LV_TEXT_ALIGN_LEFT);
    text_limit(name, place(i).w - NAME_X - BUTTONS_W);
    add_button(i, ACT_UP, CONTROLS_SQUARE, ICON_UPL, nullptr, BUTTON_END + 2 * BUTTON_STEP, cell->up);
    add_button(i, ACT_DOWN, CONTROLS_SQUARE, ICON_DOWN, nullptr, BUTTON_END + BUTTON_STEP, cell->down);
    add_button(i, ACT_REMOVE, CONTROLS_SQUARE_DANGER, ICON_CLOSE, nullptr, BUTTON_END, true);
}

static cell_t wanted(int i)
{
    cell_t cell = {};
    if (i < es.list.count) {
        cell.kind = CELL_ROW;
        cell.up = stock_edit_can_move(&es.list, i, -1);
        cell.down = stock_edit_can_move(&es.list, i, 1);
        cell.row = es.list.row[i];
    } else if (i == es.list.count) {
        cell.kind = CELL_ADD;
    }
    return cell;
}

/* Builds the cells that changed. */
static void update(void)
{
    es.c->count = 0;
    for (int i = 0; i < es.cells; i++) {
        cell_t cell = wanted(i);
        bool add = cell.kind == CELL_ADD;
        stocks_block(es.c, place(i), add ? BLOCK_ADD : cell.row.removed ? BLOCK_FLAT : BLOCK_NORMAL, GRID_TILE_RADIUS, false);
        if (memcmp(&cell, &es.cell[i], sizeof cell) == 0) {
            continue;
        }
        es.cell[i] = cell;
        lv_obj_clean(es.box[i]);
        if (add) {
            layout_rect_t at = place(i);
            stocks_add_words(es.box[i], (layout_rect_t){0, 0, at.w, at.h}, false);
        } else {
            build_row(i, &cell);
        }
    }
    stocks_show_blocks(es.c);
}

static int saved_list(const char *symbols[STOCKS_MAX])
{
    int n = settings_watch_count(es.c->settings);
    for (int i = 0; i < n; i++) {
        symbols[i] = settings_watch_symbol(es.c->settings, i);
    }
    return n;
}

static void read_list(void)
{
    const char *symbols[STOCKS_MAX];
    int n = saved_list(symbols);
    stock_edit_begin(&es.list, symbols, n);
}

void stock_edit_screen_begin(stocks_canvas_t *c)
{
    es.c = c;
    read_list();
}

void stock_edit_screen_show(const stocks_rec_t *rec)
{
    stocks_clear(es.c);
    stock_edit_names(&es.list, rec);
    memset(es.cell, 0, sizeof es.cell);
    es.cells = es.list.count + stock_edit_has_room(&es.list);
    for (int i = 0; i < es.cells; i++) {
        layout_rect_t at = place(i);
        es.box[i] = lv_obj_create(es.c->page);
        lv_obj_remove_style_all(es.box[i]);
        lv_obj_set_scrollable(es.box[i], false);
        lv_obj_set_clickable(es.box[i], false);
        lv_obj_set_pos(es.box[i], at.x, at.y);
        lv_obj_set_size(es.box[i], at.w, at.h);
    }
    update();
}

void stock_edit_screen_refresh(const stocks_rec_t *rec)
{
    const char *symbols[STOCKS_MAX];
    int n = saved_list(symbols);
    if (!stock_edit_is(&es.list, symbols, n)) {   /* the web page saved another list */
        read_list();
        stock_edit_screen_show(rec);
        return;
    }
    stock_edit_names(&es.list, rec);
    update();
}

bool stock_edit_screen_add_hit(lv_point_t p)
{
    return stock_edit_has_room(&es.list) && stocks_hit(place(es.list.count), p);
}

void stock_edit_screen_add(const char *symbol, const char *name)
{
    if (stock_edit_add(&es.list, symbol, name)) {
        save();
    }
}
