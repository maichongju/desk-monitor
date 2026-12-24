/* Editing the list of stocks: moving, removing with a way back, and adding. A removed stock keeps its row until the screen
 * is left, so the rows here can be more than the saved list. Pure C; the owner saves stock_edit_list(). */
#ifndef STOCK_EDIT_H
#define STOCK_EDIT_H

#include "stocks/stocks.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    char symbol[STOCK_SYMBOL_MAX];
    char name[STOCK_NAME_MAX];   /* "" while unknown */
    bool removed;
} stock_edit_row_t;

typedef struct {
    stock_edit_row_t row[STOCKS_MAX];
    int              count;
} stock_edit_t;

/* Starts from the saved list, without names. */
void stock_edit_begin(stock_edit_t *e, const char *const *symbols, int count);

/* Fills in the names that are still unknown. */
void stock_edit_names(stock_edit_t *e, const stocks_rec_t *rec);

/* `step` is -1 for up, 1 for down. A row trades places with its neighbour, a removed one too. */
bool stock_edit_can_move(const stock_edit_t *e, int row, int step);
bool stock_edit_move(stock_edit_t *e, int row, int step);

bool stock_edit_remove(stock_edit_t *e, int row, bool removed);   /* `removed` false is Undo */

/* Room for one more. A removed row keeps its place, so that Undo always works. */
bool stock_edit_has_room(const stock_edit_t *e);

/* Adds a stock at the end, or brings back its removed row. False when it is on the list, or there is no room. */
bool stock_edit_add(stock_edit_t *e, const char *symbol, const char *name);

/* The list to save: the rows that are not removed. `out` points into `e`. Returns how many. */
int stock_edit_list(const stock_edit_t *e, const char *out[STOCKS_MAX]);

/* Whether `symbols` is that list; false when somebody else changed the saved one. */
bool stock_edit_is(const stock_edit_t *e, const char *const *symbols, int count);

#ifdef __cplusplus
}
#endif
#endif
