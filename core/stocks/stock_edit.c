#include "stocks/stock_edit.h"

#include <stdio.h>
#include <string.h>

void stock_edit_begin(stock_edit_t *e, const char *const *symbols, int count)
{
    *e = (stock_edit_t){};
    for (int i = 0; i < count && i < STOCKS_MAX; i++) {
        snprintf(e->row[e->count++].symbol, STOCK_SYMBOL_MAX, "%s", symbols[i]);
    }
}

void stock_edit_names(stock_edit_t *e, const stocks_rec_t *rec)
{
    for (int i = 0; i < e->count; i++) {
        for (int k = 0; k < rec->count && e->row[i].name[0] == '\0'; k++) {
            if (strcmp(e->row[i].symbol, rec->s[k].symbol) == 0) {
                snprintf(e->row[i].name, STOCK_NAME_MAX, "%s", rec->s[k].name);
            }
        }
    }
}

bool stock_edit_can_move(const stock_edit_t *e, int row, int step)
{
    int to = row + step;
    return row >= 0 && row < e->count && !e->row[row].removed && to >= 0 && to < e->count;
}

bool stock_edit_move(stock_edit_t *e, int row, int step)
{
    if (!stock_edit_can_move(e, row, step)) {
        return false;
    }
    stock_edit_row_t moved = e->row[row];
    e->row[row] = e->row[row + step];
    e->row[row + step] = moved;
    return true;
}

bool stock_edit_remove(stock_edit_t *e, int row, bool removed)
{
    if (row < 0 || row >= e->count || e->row[row].removed == removed) {
        return false;
    }
    e->row[row].removed = removed;
    return true;
}

bool stock_edit_has_room(const stock_edit_t *e)
{
    return e->count < STOCKS_MAX;
}

bool stock_edit_add(stock_edit_t *e, const char *symbol, const char *name)
{
    for (int i = 0; i < e->count; i++) {
        if (strcmp(e->row[i].symbol, symbol) == 0) {
            return stock_edit_remove(e, i, false);
        }
    }
    if (!stock_edit_has_room(e)) {
        return false;
    }
    stock_edit_row_t *r = &e->row[e->count++];
    *r = (stock_edit_row_t){};
    snprintf(r->symbol, sizeof r->symbol, "%s", symbol);
    snprintf(r->name, sizeof r->name, "%s", name);
    return true;
}

int stock_edit_list(const stock_edit_t *e, const char *out[STOCKS_MAX])
{
    int n = 0;
    for (int i = 0; i < e->count; i++) {
        if (!e->row[i].removed) {
            out[n++] = e->row[i].symbol;
        }
    }
    return n;
}

bool stock_edit_is(const stock_edit_t *e, const char *const *symbols, int count)
{
    const char *mine[STOCKS_MAX];
    int n = stock_edit_list(e, mine);
    for (int i = 0; i < n && n == count; i++) {
        if (strcmp(mine[i], symbols[i]) != 0) {
            return false;
        }
    }
    return n == count;
}
