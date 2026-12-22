#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "stocks/stock_edit.h"

static stock_edit_t e;

/* The list to save, as "A B C". */
static const char *list(void)
{
    static char b[128];
    const char *s[STOCKS_MAX];
    int n = stock_edit_list(&e, s);
    b[0] = '\0';
    for (int i = 0; i < n; i++) {
        snprintf(b + strlen(b), sizeof b - strlen(b), "%s%s", i > 0 ? " " : "", s[i]);
    }
    return b;
}

static void test_move(void)
{
    stock_edit_begin(&e, (const char *[]){"A", "B", "C"}, 3);
    assert(!stock_edit_can_move(&e, 0, -1) && !stock_edit_can_move(&e, 2, 1));
    assert(!stock_edit_can_move(&e, -1, 1) && !stock_edit_can_move(&e, 3, -1));
    assert(stock_edit_move(&e, 2, -1) && strcmp(list(), "A C B") == 0);
    assert(stock_edit_move(&e, 0, 1) && strcmp(list(), "C A B") == 0);
    assert(!stock_edit_move(&e, 0, -1) && strcmp(list(), "C A B") == 0);
}

static void test_remove_and_undo(void)
{
    stock_edit_begin(&e, (const char *[]){"A", "B", "C"}, 3);
    assert(stock_edit_remove(&e, 1, true) && e.count == 3 && strcmp(list(), "A C") == 0);
    assert(!stock_edit_remove(&e, 1, true) && !stock_edit_remove(&e, 5, true));
    assert(!stock_edit_can_move(&e, 1, 1));   /* a removed row only offers Undo */
    assert(stock_edit_move(&e, 0, 1));        /* its neighbour passes it: the saved list stays the same */
    assert(strcmp(list(), "A C") == 0 && strcmp(e.row[0].symbol, "B") == 0);
    assert(stock_edit_remove(&e, 0, false) && strcmp(list(), "B A C") == 0);
    for (int i = 0; i < 3; i++) {
        stock_edit_remove(&e, i, true);
    }
    assert(strcmp(list(), "") == 0 && e.count == 3);
}

static void test_add(void)
{
    stock_edit_begin(&e, (const char *[]){"A", "B", "C", "D", "E", "F", "G"}, 7);
    assert(!stock_edit_add(&e, "B", "") && e.count == 7);   /* on the list */
    stock_edit_remove(&e, 1, true);
    assert(stock_edit_add(&e, "B", "") && e.count == 7 && strcmp(list(), "A B C D E F G") == 0);   /* the same as Undo */
    assert(stock_edit_has_room(&e) && stock_edit_add(&e, "H", "Aitch") && strcmp(e.row[7].name, "Aitch") == 0);
    assert(!stock_edit_has_room(&e) && !stock_edit_add(&e, "I", ""));
    stock_edit_remove(&e, 0, true);
    assert(!stock_edit_has_room(&e) && !stock_edit_add(&e, "I", ""));   /* its row waits for Undo */
}

static void test_names_and_same(void)
{
    static stocks_rec_t rec = {.count = 2, .s = {{.symbol = "B", .name = "Bee"}, {.symbol = "A"}}};
    stock_edit_begin(&e, (const char *[]){"A", "B"}, 2);
    stock_edit_names(&e, &rec);
    assert(strcmp(e.row[0].name, "") == 0 && strcmp(e.row[1].name, "Bee") == 0);
    assert(stock_edit_is(&e, (const char *[]){"A", "B"}, 2) && !stock_edit_is(&e, (const char *[]){"B", "A"}, 2));
    assert(!stock_edit_is(&e, (const char *[]){"A"}, 1));
    stock_edit_remove(&e, 0, true);
    assert(stock_edit_is(&e, (const char *[]){"B"}, 1));
}

int main(void)
{
    test_move();
    test_remove_and_undo();
    test_add();
    test_names_and_same();
    printf("test_stock_edit: ok\n");
    return 0;
}
