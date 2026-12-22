/* "Add stock": twelve popular stocks; after a tap on the field the keyboard, with up to four matches beside the field. A
 * pause in typing asks the symbol search, which runs off the UI task; the check key asks about exactly what is typed. */
#include "stocks_blocks.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "keyboard.h"
#include "text.h"

constexpr int FIELD_H = 72;
constexpr int FIELD_W = 300;             /* beside the matches */
constexpr int FIELD_WIDE_W = 420;        /* beside a message */
constexpr int FIELD_PAD = 25;
constexpr int HINT_Y = 44;               /* all from the top of the field */
constexpr int TEXT_Y = 46;
constexpr int CARET_Y = 19;
constexpr int CARET_W = 3;
constexpr int CARET_H = 34;
constexpr int CARET_GAP = 6;
constexpr int MESSAGE_GAP = 24;
constexpr int KEYBOARD_GAP = 9;

constexpr int POPULAR_COUNT = 12;
constexpr int POPULAR_COLUMNS = 4;
constexpr int TILE_PAD = 19;
constexpr int TILE_SYMBOL_Y = 40;
constexpr int TILE_NAME_Y = 67;
constexpr int MATCH_SYMBOL_Y = 31;
constexpr int MATCH_NAME_Y = 58;

constexpr uint32_t SEARCH_DELAY_MS = 350;   /* typing pauses this long before the search runs */
constexpr uint32_t POLL_MS = 100;

static const stock_match_t POPULAR[POPULAR_COUNT] = {
    {"AAPL", "Apple"},    {"MSFT", "Microsoft"}, {"NVDA", "Nvidia"}, {"AMZN", "Amazon"},
    {"GOOG", "Alphabet"}, {"META", "Meta"},      {"TSLA", "Tesla"},  {"BRK-B", "Berkshire"},
    {"JPM", "JPMorgan"},  {"V", "Visa"},         {"WMT", "Walmart"}, {"XOM", "Exxon Mobil"},
};

static struct {
    stocks_canvas_t *c;                 /* nullptr while closed */
    stock_search_t  *search;
    stock_add_fn_t   added;
    lv_timer_t      *poll;
    keyboard_t       board;
    bool             typing, dirty;     /* dirty: the text has not been searched for */
    uint32_t         typed_at;
    char             text[STOCK_SEARCH_QUERY_MAX + 1];
    char             searched[STOCK_SEARCH_QUERY_MAX + 1];   /* what the running or last search was for */
    size_t           len;
    stock_match_t    match[STOCK_SEARCH_MAX];
    size_t           matches;
    const char      *message;           /* shown in place of matches */
    bool             warn;
    lv_obj_t        *words, *caret, *beside;   /* the typed text, its cursor, and the matches or the message */
} as;

/* ---- places ---- */

static layout_rect_t place_field(void)
{
    int w = !as.typing ? GRID_W : as.matches > 0 ? FIELD_W : FIELD_WIDE_W;
    return (layout_rect_t){GRID_MARGIN, GRID_TOP, (int16_t)w, FIELD_H};
}

static layout_rect_t place_match(int i)
{
    constexpr int X = GRID_MARGIN + FIELD_W + GRID_TILE_GAP;
    return stocks_cell((layout_rect_t){X, GRID_TOP, GRID_RIGHT - X, FIELD_H}, i, (int)as.matches, false);
}

static layout_rect_t place_popular(int i)
{
    constexpr int Y = GRID_TOP + FIELD_H + GRID_GAP;
    layout_rect_t row = stocks_cell((layout_rect_t){GRID_MARGIN, Y, GRID_W, GRID_BOTTOM - Y}, i / POPULAR_COLUMNS,
                                    POPULAR_COUNT / POPULAR_COLUMNS, true);
    return stocks_cell(row, i % POPULAR_COLUMNS, POPULAR_COLUMNS, false);
}

/* ---- drawing ---- */

/* A stock to choose. One that is on the list steps back and has a tick. */
static void add_tile(lv_obj_t *parent, layout_rect_t at, const stock_match_t *m, int symbol_y, int name_y)
{
    bool have = stocks_on_list(as.c->settings, m->symbol);
    int room = at.w - 2 * TILE_PAD - (have ? STYLE_ICON_24 + GRID_TILE_GAP : 0);
    stocks_block(as.c, at, have ? BLOCK_FLAT : BLOCK_NORMAL, GRID_TILE_RADIUS, false);
    text_place(text_create(parent, STYLE_BODY, have ? STYLE_QUIET : STYLE_TEXT, m->symbol), at.x + TILE_PAD, at.y + symbol_y,
               LV_TEXT_ALIGN_LEFT);
    lv_obj_t *name = text_create(parent, STYLE_LABEL, STYLE_QUIET, m->name);
    text_place(name, at.x + TILE_PAD, at.y + name_y, LV_TEXT_ALIGN_LEFT);
    text_limit(name, room);
    if (have) {
        lv_obj_set_pos(icon_create(parent, ICON_CHECK, STYLE_ICON_24, STYLE_QUIET), at.x + at.w - TILE_PAD - STYLE_ICON_24,
                       at.y + (at.h - STYLE_ICON_24) / 2);
    }
}

static void show_text(void)
{
    const char *shown = as.text;
    while (text_width(STYLE_TITLE, shown) > FIELD_W - 2 * FIELD_PAD - CARET_GAP - CARET_W) {
        shown++;   /* the end of a long text is what is being typed */
    }
    text_set(as.words, shown);
    lv_obj_set_x(as.caret, GRID_MARGIN + FIELD_PAD + text_width(STYLE_TITLE, shown) + (shown[0] != '\0' ? CARET_GAP : 0));
}

/* The field and what stands beside it. */
static void show_row(void)
{
    as.c->count = 0;
    stocks_block(as.c, place_field(), BLOCK_NORMAL, GRID_BLOCK_RADIUS, false);
    lv_obj_clean(as.beside);
    for (size_t i = 0; i < as.matches; i++) {
        add_tile(as.beside, place_match((int)i), &as.match[i], MATCH_SYMBOL_Y, MATCH_NAME_Y);
    }
    if (as.matches == 0) {
        layout_rect_t field = place_field();
        text_place(text_create(as.beside, STYLE_BODY, as.warn ? STYLE_WARNING : STYLE_QUIET, as.message),
                   field.x + field.w + MESSAGE_GAP, field.y + HINT_Y, LV_TEXT_ALIGN_LEFT);
    }
    stocks_show_blocks(as.c);
}

static void show_message(const char *message, bool warn)
{
    if (as.matches == 0 && as.message == message && as.warn == warn) {
        return;
    }
    as.matches = 0;
    as.message = message;
    as.warn = warn;
    show_row();
}

static const char *hint(void)
{
    static const char HINT[] = "Type a symbol or a company name.", NOTHING[] = "";
    return as.len == 0 ? HINT : NOTHING;
}

static void show_popular(void)
{
    stocks_clear(as.c);
    layout_rect_t field = place_field();
    stocks_block(as.c, field, BLOCK_NORMAL, GRID_BLOCK_RADIUS, false);
    text_place(text_create(as.c->page, STYLE_BODY, STYLE_QUIET, "Symbol or company name"), field.x + FIELD_PAD, field.y + HINT_Y,
               LV_TEXT_ALIGN_LEFT);
    for (int i = 0; i < POPULAR_COUNT; i++) {
        add_tile(as.c->page, place_popular(i), &POPULAR[i], TILE_SYMBOL_Y, TILE_NAME_Y);
    }
    stocks_show_blocks(as.c);
}

/* ---- typing and searching ---- */

static void type_char(char c)
{
    if (as.len >= STOCK_SEARCH_QUERY_MAX || (c == ' ' && (as.len == 0 || as.text[as.len - 1] == ' '))) {
        return;
    }
    as.text[as.len++] = (char)toupper((unsigned char)c);
    as.text[as.len] = '\0';
}

static void discard_search(void)
{
    if (as.search != nullptr) {
        stock_search_discard(as.search);
    }
}

static void edited(void)
{
    show_text();
    show_message(hint(), false);
    as.dirty = as.len > 0;
    as.typed_at = lv_tick_get();
    discard_search();   /* an answer to older text is not wanted */
}

static void start_search(void)
{
    if (as.search == nullptr || !stock_search_start(as.search, as.text, false)) {
        return;
    }
    snprintf(as.searched, sizeof as.searched, "%s", as.text);
    as.dirty = false;
    show_message("Searching...", false);
}

static void on_char(char c, void *user)
{
    (void)user;
    type_char(c);
    edited();
}

static void on_backspace(void *user)
{
    (void)user;
    if (as.len > 0) {
        as.text[--as.len] = '\0';
        edited();
    }
}

/* The check key: the typed text is a whole symbol, which one quote call confirms. */
static void on_check(void *user)
{
    (void)user;
    if (as.len == 0 || as.search == nullptr) {
        return;
    }
    stock_search_discard(as.search);
    if (!stock_search_start(as.search, as.text, true)) {
        if (stock_search_state(as.search) == STOCK_SEARCH_IDLE) {
            show_message("That is not a symbol. Pick a match.", false);
        }
        return;
    }
    snprintf(as.searched, sizeof as.searched, "%s", as.text);
    as.dirty = false;
    show_message("Checking...", false);
}

static void show_keyboard(void)
{
    stocks_clear(as.c);
    as.typing = true;
    layout_rect_t field = place_field();
    as.words = text_at(as.c->page, field.x + FIELD_PAD, field.y + TEXT_Y, LV_TEXT_ALIGN_LEFT, STYLE_TITLE, STYLE_TEXT);
    as.caret = lv_obj_create(as.c->page);
    lv_obj_remove_style_all(as.caret);
    lv_obj_set_clickable(as.caret, false);
    lv_obj_set_size(as.caret, CARET_W, CARET_H);
    lv_obj_set_y(as.caret, field.y + CARET_Y);
    lv_obj_set_style_bg_color(as.caret, STYLE_MAIN, 0);
    lv_obj_set_style_bg_opa(as.caret, LV_OPA_COVER, 0);
    as.beside = lv_obj_create(as.c->page);
    lv_obj_remove_style_all(as.beside);
    lv_obj_set_clickable(as.beside, false);
    lv_obj_set_scrollable(as.beside, false);
    lv_obj_set_size(as.beside, LAYOUT_SCREEN_W, field.y + field.h);
    keyboard_build(&as.board, as.c->page, GRID_MARGIN, field.y + field.h + KEYBOARD_GAP,
                   &(keyboard_cfg_t){.look = keyboard_look_grid(), .capitals = true, .key_font = STYLE_TITLE.font,
                                     .small_font = STYLE_BODY.font, .text = STYLE_TEXT, .dim = STYLE_TEXT, .before_space = '.',
                                     .after_space = '-', .on_char = on_char, .on_back = on_backspace, .on_go = on_check});
    show_text();
    as.matches = 0;
    as.message = hint();
    as.warn = false;
    show_row();
}

/* ---- the answers ---- */

static void choose(const stock_match_t *m)
{
    if (!stocks_on_list(as.c->settings, m->symbol) && settings_watch_count(as.c->settings) < STOCKS_MAX) {
        stock_match_t chosen = *m;   /* the screen closes and forgets its matches */
        as.added(chosen.symbol, chosen.name);
    }
}

static void take_answer(void)
{
    static const char NO_CONNECTION[] = "No connection. Try again.";
    stock_match_t found[STOCK_SEARCH_MAX];
    size_t n;
    stock_search_status_t status;
    bool check;
    if (!stock_search_take(as.search, found, STOCK_SEARCH_MAX, &n, &status, &check)) {
        return;
    }
    if (strcmp(as.searched, as.text) != 0) {
        as.dirty = as.len > 0;   /* typed on meanwhile: this answer is for older text */
    } else if (status == STOCK_SEARCH_NETWORK) {
        show_message(NO_CONNECTION, true);
    } else if (check && status == STOCK_SEARCH_OK && n > 0) {
        if (stocks_on_list(as.c->settings, found[0].symbol)) {
            memcpy(as.match, found, sizeof found[0]);   /* with its tick */
            as.matches = 1;
            show_row();
        } else {
            choose(&found[0]);
        }
    } else if (check) {
        show_message("No such stock.", false);
    } else if (status == STOCK_SEARCH_OK) {
        memcpy(as.match, found, n * sizeof found[0]);
        as.matches = n;
        show_row();
    } else if (status == STOCK_SEARCH_NO_MATCH || status == STOCK_SEARCH_BAD_QUERY) {
        show_message("No stock found. Check the spelling.", false);
    } else {
        show_message("The search did not work. Try again.", true);
    }
}

static void poll_cb(lv_timer_t *t)
{
    (void)t;
    if (as.c == nullptr || !as.typing || as.search == nullptr) {
        return;
    }
    take_answer();
    if (as.c != nullptr && as.dirty && lv_tick_elaps(as.typed_at) >= SEARCH_DELAY_MS) {
        start_search();
    }
}

/* ---- the screen ---- */

void stock_add_screen_set_search(stock_search_t *search)
{
    as.search = search;
}

static void forget_text(void)
{
    discard_search();
    as.text[0] = as.searched[0] = '\0';
    as.len = 0;
    as.typing = as.dirty = false;
    as.matches = 0;
}

void stock_add_screen_open(stocks_canvas_t *c, const char *typed, stock_add_fn_t added)
{
    as.c = c;
    as.added = added;
    forget_text();
    if (as.poll == nullptr) {
        as.poll = lv_timer_create(poll_cb, POLL_MS, nullptr);
    }
    lv_timer_resume(as.poll);
    if (typed == nullptr) {
        show_popular();
        return;
    }
    for (const char *p = typed; *p != '\0'; p++) {
        type_char(*p);
    }
    show_keyboard();
    start_search();
}

void stock_add_screen_close(void)
{
    forget_text();
    as.c = nullptr;
    lv_timer_pause(as.poll);
}

bool stock_add_screen_back(void)
{
    if (!as.typing) {
        return false;
    }
    forget_text();
    show_popular();
    return true;
}

void stock_add_screen_clicked(lv_point_t p)
{
    if (!as.typing && stocks_hit(place_field(), p)) {
        show_keyboard();
        return;
    }
    for (int i = 0; i < (as.typing ? (int)as.matches : POPULAR_COUNT); i++) {
        if (stocks_hit(as.typing ? place_match(i) : place_popular(i), p)) {
            choose(as.typing ? &as.match[i] : &POPULAR[i]);
            return;
        }
    }
}
