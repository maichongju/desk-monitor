#include "stock_add_screen.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "stocks_style.h"
#include "theme.h"

/* Every number below is measured from docs/mockups/stocks.html (G3 and G4, 1280 x 452 with the 40 px bar), in the
 * screen's own coordinates. */
#define MARGIN     36
#define AREA_W     1280
#define AREA_H     452
#define FIELD_Y    48
#define FIELD_H    64
#define MSG_Y      114
#define MSG_H      40
#define KB_Y       158
#define KB_W       1208
#define KEY_H      62
#define KEY_GAP    6
#define POP_Y      128
#define POP_W      293
#define POP_H      82
#define POP_STEP_X 305
#define POP_STEP_Y 94
#define CHIP_SUB_MAX 160
#define SEARCH_DELAY_MS 350   /* typing pauses this long before the search runs */

#define KEY_BG      MIST
#define COL_GO_ICON lv_color_hex(0x06101C)

typedef enum : uint8_t { K_CHAR, K_FIXED, K_SHIFT, K_BKSP, K_SYM, K_GO } kind_t;

typedef struct {
    kind_t     kind;
    uint8_t    slot;    /* K_CHAR: index into the 26 letter positions */
    char       ch;      /* K_FIXED: what the key types */
    lv_obj_t  *obj, *label, *img;
} kbkey_t;

typedef struct {
    const char *symbol, *name;
} popular_t;

static const popular_t POPULAR[12] = {
    {"AAPL", "Apple"},      {"MSFT", "Microsoft"}, {"NVDA", "Nvidia"},    {"AMZN", "Amazon"},
    {"GOOGL", "Alphabet"},  {"META", "Meta"},      {"TSLA", "Tesla"},     {"BRK-B", "Berkshire"},
    {"JPM", "JPMorgan"},    {"V", "Visa"},         {"WMT", "Walmart"},    {"XOM", "Exxon Mobil"},
};

static const char LETTERS[] = "qwertyuiopasdfghjklzxcvbnm";
static const char SYMBOLS[] = "1234567890-'()&/:;+#@!?\"*=";
constexpr int CHAR_KEYS = 26;
constexpr int MAX_KEYS = CHAR_KEYS + 7;   /* + shift, backspace, ?123, period, space, minus, go */

static struct {
    settings_t               *settings;
    stock_search_t           *search;
    stock_add_done_fn_t       done;
    stock_add_visibility_fn_t visibility;
    lv_obj_t                 *root, *field, *field_text, *field_hint, *caret, *count, *msg, *chips, *kb, *pop;
    lv_obj_t                 *chip[STOCK_SEARCH_MAX], *chip_sym[STOCK_SEARCH_MAX], *chip_name[STOCK_SEARCH_MAX];
    lv_obj_t                 *tile[12];
    lv_timer_t               *poll;
    kbkey_t                   keys[MAX_KEYS];
    int                       key_count;
    char                      text[STOCK_SEARCH_QUERY_MAX + 1];
    char                      searched[STOCK_SEARCH_QUERY_MAX + 1];   /* the text the running or last search was for */
    size_t                    len;
    bool                      open, typing, lower, symbols, dirty;
    uint32_t                  typed_at;
    stock_match_t             results[STOCK_SEARCH_MAX];
    size_t                    count_results;
} as;

/* ---- builders ---- */

static lv_obj_t *box(lv_obj_t *parent, int x, int y, int w, int h)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_scrollable(o, false);
    lv_obj_set_clickable(o, false);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    return o;
}

static lv_obj_t *text(lv_obj_t *parent, const lv_font_t *font, lv_color_t color, const char *s)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_label_set_text(l, s);
    return l;
}

/* A label whose line box is centred on the mockup's text box (top `y`, height `h`). */
static lv_obj_t *text_at(lv_obj_t *parent, const lv_font_t *font, lv_color_t color, int x, int y, int h, const char *s)
{
    lv_obj_t *l = text(parent, font, color, s);
    lv_obj_set_pos(l, x, y + (h - (int)lv_font_get_line_height(font)) / 2);
    return l;
}

static lv_obj_t *icon(lv_obj_t *parent, icon_t id, int px, lv_color_t color)
{
    lv_obj_t *img = lv_image_create(parent);
    lv_image_set_src(img, px == 26 ? icons_26[id] : px == 24 ? icons_24[id] : icons_20[id]);
    lv_obj_set_style_image_recolor(img, color, 0);
    lv_obj_set_style_image_recolor_opa(img, LV_OPA_COVER, 0);
    return img;
}

/* ---- what is on the list ---- */

static bool on_list(const char *symbol)
{
    for (int i = 0; i < settings_watch_count(as.settings); i++) {
        if (strcmp(settings_watch_symbol(as.settings, i), symbol) == 0) {
            return true;
        }
    }
    return false;
}

static void add_symbol(const char *symbol)
{
    int n = settings_watch_count(as.settings);
    if (n >= STOCKS_MAX || on_list(symbol)) {
        return;
    }
    const char *list[STOCKS_MAX];
    for (int i = 0; i < n; i++) {
        list[i] = settings_watch_symbol(as.settings, i);
    }
    list[n] = symbol;
    char added[STOCK_SYMBOL_MAX];
    snprintf(added, sizeof added, "%s", symbol);
    settings_set_watchlist(as.settings, list, (size_t)n + 1, lv_tick_get());
    stock_add_screen_close();
    if (as.done != nullptr) {
        as.done(added);
    }
}

/* ---- state shown on screen ---- */

static void show_message(const char *s, lv_color_t color)
{
    lv_obj_set_hidden(as.chips, true);
    lv_label_set_text(as.msg, s);
    lv_obj_set_style_text_color(as.msg, color, 0);
    lv_obj_set_hidden(as.msg, false);
}

static void show_results(void)
{
    lv_obj_set_hidden(as.msg, true);
    for (size_t i = 0; i < STOCK_SEARCH_MAX; i++) {
        bool on = i < as.count_results;
        lv_obj_set_hidden(as.chip[i], !on);
        if (!on) {
            continue;
        }
        lv_label_set_text(as.chip_sym[i], as.results[i].symbol);
        lv_label_set_text(as.chip_name[i], as.results[i].name);
        lv_obj_set_width(as.chip_name[i], LV_SIZE_CONTENT);   /* its own width, up to CHIP_SUB_MAX, then dots */
        lv_obj_update_layout(as.chip_name[i]);
        if (lv_obj_get_width(as.chip_name[i]) > CHIP_SUB_MAX) {
            lv_obj_set_width(as.chip_name[i], CHIP_SUB_MAX);
        }
        lv_obj_set_hidden(as.chip_name[i], as.results[i].name[0] == '\0');
        lv_obj_set_style_border_color(as.chip[i], i == 0 ? COL_COOL : MIST, 0);
        lv_obj_set_style_border_opa(as.chip[i], i == 0 ? LV_OPA_COVER : 31, 0);   /* the first match is outlined */
        lv_obj_set_style_opa(as.chip[i], on_list(as.results[i].symbol) ? LV_OPA_40 : LV_OPA_COVER, 0);
    }
    lv_obj_set_hidden(as.chips, false);
}

static void show_hint(void)
{
    as.count_results = 0;
    show_message(as.len == 0 ? "Type a symbol or a company name." : "", DIM);
}

static void show_text(void)
{
    lv_label_set_text(as.field_text, as.text);
    lv_obj_set_hidden(as.field_hint, as.len > 0);
    lv_label_set_text_fmt(as.count, "%d of %d", settings_watch_count(as.settings), STOCKS_MAX);
}

static void show_mode(void)
{
    lv_obj_set_hidden(as.pop, as.typing);
    lv_obj_set_hidden(as.kb, !as.typing);
    lv_obj_set_hidden(as.caret, !as.typing);
    lv_obj_set_hidden(as.msg, !as.typing);
    lv_obj_set_hidden(as.chips, true);
    lv_obj_set_style_border_color(as.field, as.typing ? COL_COOL : MIST, 0);
    lv_obj_set_style_border_opa(as.field, as.typing ? LV_OPA_COVER : 31, 0);
    if (as.typing) {
        show_hint();
    }
    for (int i = 0; i < 12; i++) {
        bool have = on_list(POPULAR[i].symbol);
        lv_obj_set_style_opa(as.tile[i], have ? LV_OPA_40 : LV_OPA_COVER, 0);
        lv_obj_set_hidden(lv_obj_get_child(as.tile[i], 2), !have);
    }
}

static char key_char(const kbkey_t *k)
{
    if (k->kind == K_FIXED) {
        return k->ch;
    }
    return as.symbols ? SYMBOLS[k->slot] : LETTERS[k->slot];
}

static void relabel(void)
{
    for (int i = 0; i < as.key_count; i++) {
        kbkey_t *k = &as.keys[i];
        if (k->kind == K_CHAR) {
            char s[2] = {key_char(k), '\0'};
            lv_label_set_text(k->label, s);
        } else if (k->kind == K_SYM) {
            lv_label_set_text(k->label, as.symbols ? "abc" : "?123");
        } else if (k->kind == K_SHIFT) {
            lv_obj_set_style_image_recolor(k->img, as.symbols ? COL_FAINT : (as.lower ? COL_COOL : MIST), 0);
        }
    }
}

/* ---- typing and searching ---- */

static void type_char(char c)
{
    if (as.len >= STOCK_SEARCH_QUERY_MAX || (c == ' ' && (as.len == 0 || as.text[as.len - 1] == ' '))) {
        return;
    }
    if (isalpha((unsigned char)c) && !as.lower) {
        c = (char)toupper((unsigned char)c);
    }
    as.text[as.len++] = c;
    as.text[as.len] = '\0';
}

static void edited(void)
{
    show_text();
    show_hint();
    as.dirty = as.len > 0;
    as.typed_at = lv_tick_get();
    if (as.search != nullptr) {
        stock_search_discard(as.search);   /* an answer to older text is not wanted */
    }
}

static void start_search(void)
{
    if (as.search == nullptr || !stock_search_start(as.search, as.text, false)) {
        return;
    }
    snprintf(as.searched, sizeof as.searched, "%s", as.text);
    as.dirty = false;
    show_message("Searching...", DIM);
}

/* The check key: the typed text is a whole ticker, which one quote call confirms. */
static void check_ticker(void)
{
    if (as.len == 0 || as.search == nullptr) {
        return;
    }
    stock_search_discard(as.search);
    if (!stock_search_start(as.search, as.text, true)) {
        if (stock_search_state(as.search) == STOCK_SEARCH_IDLE) {
            show_message("That is not a symbol. Pick a match.", DOWN);
        }
        return;
    }
    snprintf(as.searched, sizeof as.searched, "%s", as.text);
    as.dirty = false;
    show_message("Checking...", DIM);
}

static void key_clicked(lv_event_t *e)
{
    const kbkey_t *k = lv_event_get_user_data(e);
    switch (k->kind) {
    case K_CHAR:
    case K_FIXED:
        type_char(key_char(k));
        edited();
        break;
    case K_BKSP:
        if (as.len > 0) {
            as.text[--as.len] = '\0';
            edited();
        }
        break;
    case K_SHIFT:
        if (!as.symbols) {
            as.lower = !as.lower;
            relabel();
        }
        break;
    case K_SYM:
        as.symbols = !as.symbols;
        relabel();
        break;
    case K_GO:
        check_ticker();
        break;
    }
}

static lv_obj_t *make_key(lv_obj_t *row, kind_t kind, int slot, char ch, int grow, bool dim_bg)
{
    kbkey_t *k = &as.keys[as.key_count++];
    *k = (kbkey_t){.kind = kind, .slot = (uint8_t)slot, .ch = ch};
    k->obj = box(row, 0, 0, 0, KEY_H);
    lv_obj_set_flex_grow(k->obj, (uint8_t)grow);
    lv_obj_set_style_radius(k->obj, 8, 0);
    lv_obj_set_style_bg_color(k->obj, kind == K_GO ? COL_COOL : KEY_BG, 0);
    lv_obj_set_style_bg_opa(k->obj, kind == K_GO ? LV_OPA_COVER : (dim_bg ? 10 : 20), 0);   /* 4 and 8 percent */
    lv_obj_set_style_bg_opa(k->obj, kind == K_GO ? LV_OPA_80 : 60, LV_STATE_PRESSED);
    lv_obj_set_clickable(k->obj, true);
    lv_obj_add_event_cb(k->obj, key_clicked, LV_EVENT_CLICKED, k);
    return k->obj;
}

static void key_text(kbkey_t *k, const lv_font_t *font, lv_color_t color)
{
    k->label = text(k->obj, font, color, "");
    lv_obj_center(k->label);
}

static void key_icon(kbkey_t *k, icon_t id, lv_color_t color)
{
    k->img = icon(k->obj, id, 26, color);
    lv_obj_center(k->img);
}

static lv_obj_t *key_row(int index, int pad)
{
    lv_obj_t *r = box(as.kb, 0, index * (KEY_H + KEY_GAP), KB_W, KEY_H);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(r, KEY_GAP, 0);
    lv_obj_set_style_pad_hor(r, pad, 0);
    return r;
}

static void build_keyboard(lv_obj_t *parent)
{
    as.kb = box(parent, MARGIN, KB_Y, KB_W, 4 * KEY_H + 3 * KEY_GAP);
    as.key_count = 0;

    static const int row_len[3] = {10, 9, 7};
    int slot = 0;
    for (int r = 0; r < 3; r++) {
        lv_obj_t *row = key_row(r, r == 1 ? 58 : 0);
        if (r == 2) {
            kbkey_t *k = &as.keys[as.key_count];
            make_key(row, K_SHIFT, 0, 0, 3, false);   /* 1.5 : 1 against the letters' 2 */
            key_icon(k, ICON_SHIFT, MIST);
        }
        for (int i = 0; i < row_len[r]; i++, slot++) {
            kbkey_t *k = &as.keys[as.key_count];
            make_key(row, K_CHAR, slot, 0, 2, false);
            key_text(k, FONT_KEY, MIST);
        }
        if (r == 2) {
            kbkey_t *k = &as.keys[as.key_count];
            make_key(row, K_BKSP, 0, 0, 3, false);
            key_icon(k, ICON_BKSP, MIST);
        }
    }

    /* Bottom row: ?123, period, space, minus, check, in the mockup's 1.5 : 1 : 5 : 1 : 1.5. */
    lv_obj_t *row = key_row(3, 0);
    kbkey_t *k = &as.keys[as.key_count];
    make_key(row, K_SYM, 0, 0, 3, true);
    key_text(k, FONT_KEY_SM, DIM);
    k = &as.keys[as.key_count];
    make_key(row, K_FIXED, 0, '.', 2, false);
    key_text(k, FONT_KEY, MIST);
    lv_label_set_text(k->label, ".");
    make_key(row, K_FIXED, 0, ' ', 10, true);
    k = &as.keys[as.key_count];
    make_key(row, K_FIXED, 0, '-', 2, false);
    key_text(k, FONT_KEY, MIST);
    lv_label_set_text(k->label, "-");
    k = &as.keys[as.key_count];
    make_key(row, K_GO, 0, 0, 3, false);
    key_icon(k, ICON_CHECK, COL_GO_ICON);
    relabel();
}

/* ---- results, popular tickers and the poll ---- */

static void chip_clicked(lv_event_t *e)
{
    size_t i = (size_t)(uintptr_t)lv_event_get_user_data(e);
    if (i < as.count_results) {
        add_symbol(as.results[i].symbol);
    }
}

static void tile_clicked(lv_event_t *e)
{
    add_symbol(POPULAR[(size_t)(uintptr_t)lv_event_get_user_data(e)].symbol);
}

static void poll_cb(lv_timer_t *t)
{
    (void)t;
    if (!as.open || as.search == nullptr) {
        return;
    }
    stock_match_t found[STOCK_SEARCH_MAX];
    size_t n;
    stock_search_status_t st;
    bool was_check;
    if (stock_search_take(as.search, found, STOCK_SEARCH_MAX, &n, &st, &was_check)) {
        if (strcmp(as.searched, as.text) != 0) {
            as.dirty = as.len > 0;   /* typed on meanwhile: this answer is for older text */
        } else if (was_check) {
            if (st == STOCK_SEARCH_OK && n > 0) {
                add_symbol(found[0].symbol);
                return;
            }
            show_message(st == STOCK_SEARCH_NETWORK ? "No connection. Try again." : "No such stock.",
                         st == STOCK_SEARCH_NETWORK ? DOWN : DIM);
        } else {
            memcpy(as.results, found, n * sizeof found[0]);
            as.count_results = n;
            if (st == STOCK_SEARCH_OK) {
                show_results();
            } else if (st == STOCK_SEARCH_NO_MATCH || st == STOCK_SEARCH_BAD_QUERY) {
                show_message("No stock found. Check the spelling.", DIM);
            } else {
                show_message(st == STOCK_SEARCH_NETWORK ? "No connection. Try again." : "The search did not work. Try again.",
                             DOWN);
            }
        }
    }
    if (as.dirty && as.typing && lv_tick_elaps(as.typed_at) >= SEARCH_DELAY_MS) {
        start_search();
    }
}

static void field_clicked(lv_event_t *e)
{
    (void)e;
    if (!as.typing) {
        as.typing = true;
        show_mode();
    }
}

/* ---- screen ---- */

static lv_obj_t *build_chip(lv_obj_t *parent, size_t i)
{
    lv_obj_t *c = box(parent, 0, 0, LV_SIZE_CONTENT, MSG_H);
    lv_obj_set_style_pad_hor(c, 16, 0);
    lv_obj_set_style_radius(c, 10, 0);
    lv_obj_set_style_border_width(c, 1, 0);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(c, 10, 0);
    lv_obj_set_clickable(c, true);
    lv_obj_add_event_cb(c, chip_clicked, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
    as.chip_sym[i] = text(c, FONT_TEXT, MIST, "");
    as.chip_name[i] = text(c, FONT_LABEL, DIM, "");
    lv_label_set_long_mode(as.chip_name[i], LV_LABEL_LONG_DOT);
    lv_obj_set_height(as.chip_name[i], (int)lv_font_get_line_height(FONT_LABEL));   /* one line, then dots */
    return c;
}

static void build_popular(lv_obj_t *parent)
{
    as.pop = box(parent, 0, 0, AREA_W, AREA_H);
    for (int i = 0; i < 12; i++) {
        int x = MARGIN + (i % 4) * POP_STEP_X, y = POP_Y + (i / 4) * POP_STEP_Y;
        lv_obj_t *t = box(as.pop, x, y, POP_W, POP_H);
        as.tile[i] = t;
        lv_obj_set_style_radius(t, 12, 0);
        lv_obj_set_style_bg_color(t, MIST, 0);
        lv_obj_set_style_bg_opa(t, 15, 0);   /* 6 percent */
        lv_obj_set_style_bg_opa(t, 40, LV_STATE_PRESSED);
        lv_obj_set_clickable(t, true);
        lv_obj_add_event_cb(t, tile_clicked, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
        text_at(t, FONT_TEXT, MIST, 18, 17, 26, POPULAR[i].symbol);
        text_at(t, FONT_LABEL, DIM, 18, 43, 22, POPULAR[i].name);
        lv_obj_t *check = icon(t, ICON_CHECK, 24, UP);
        lv_obj_set_pos(check, POP_W - 16 - 24, (POP_H - 24) / 2);
    }
}

void stock_add_screen_set_search(stock_search_t *search)
{
    as.search = search;
}

lv_obj_t *stock_add_screen_build(lv_obj_t *parent, settings_t *settings, stock_add_done_fn_t done,
                                 stock_add_visibility_fn_t visibility)
{
    as.settings = settings;
    as.done = done;
    as.visibility = visibility;
    as.root = box(parent, 0, 0, AREA_W, AREA_H);
    lv_obj_set_clickable(as.root, true);   /* swallows taps so nothing behind it reacts */

    /* The field: typed text (or its hint) and a caret, the count at the right, a line under it. */
    as.field = box(as.root, MARGIN, FIELD_Y, KB_W, FIELD_H);
    lv_obj_set_style_border_side(as.field, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_width(as.field, 2, 0);
    lv_obj_set_style_border_color(as.field, MIST, 0);
    lv_obj_set_style_border_opa(as.field, 31, 0);
    lv_obj_set_clickable(as.field, true);
    lv_obj_add_event_cb(as.field, field_clicked, LV_EVENT_CLICKED, nullptr);
    lv_obj_t *tx = box(as.field, 0, 16, 1100, 30);
    lv_obj_set_flex_flow(tx, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(tx, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    as.field_text = text(tx, FONT_KEY, MIST, "");
    as.caret = box(tx, 0, 0, 2, 30);
    lv_obj_set_style_bg_color(as.caret, COL_COOL, 0);
    lv_obj_set_style_bg_opa(as.caret, LV_OPA_COVER, 0);
    lv_obj_set_style_margin_left(as.caret, 2, 0);
    as.field_hint = text(as.field, FONT_KEY, COL_FAINT, "Symbol or company name");
    lv_obj_set_pos(as.field_hint, 0, 16);
    as.count = text(as.field, FONT_LABEL, DIM, "");
    lv_obj_align(as.count, LV_ALIGN_TOP_RIGHT, 0, 20);

    /* The matches, or a short message in their place. */
    as.msg = text_at(as.root, FONT_LABEL, DIM, MARGIN, MSG_Y, MSG_H, "");
    as.chips = box(as.root, MARGIN, MSG_Y, KB_W, MSG_H);
    lv_obj_set_flex_flow(as.chips, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(as.chips, 12, 0);
    for (size_t i = 0; i < STOCK_SEARCH_MAX; i++) {
        as.chip[i] = build_chip(as.chips, i);
    }

    build_popular(as.root);
    build_keyboard(as.root);
    as.poll = lv_timer_create(poll_cb, 100, nullptr);
    lv_timer_pause(as.poll);
    lv_obj_set_hidden(as.root, true);
    return as.root;
}

static void reset(void)
{
    as.text[0] = '\0';
    as.searched[0] = '\0';
    as.len = 0;
    as.symbols = false;
    as.lower = false;
    as.dirty = false;
    as.typing = false;
    as.count_results = 0;
    relabel();
    show_text();
    show_mode();
}

void stock_add_screen_open(void)
{
    if (as.search != nullptr) {
        stock_search_discard(as.search);   /* a result left over from an earlier visit is not this one's */
    }
    reset();
    as.open = true;
    lv_timer_resume(as.poll);
    lv_obj_set_hidden(as.root, false);
    if (as.visibility != nullptr) {
        as.visibility(true);
    }
}

void stock_add_screen_open_with(const char *typed)
{
    stock_add_screen_open();
    as.typing = true;
    for (const char *p = typed; p != nullptr && *p != '\0'; p++) {
        type_char(*p);
    }
    show_mode();
    show_text();
    show_hint();
    start_search();
}

void stock_add_screen_back(void)
{
    if (as.open && as.typing) {
        reset();
        if (as.search != nullptr) {
            stock_search_discard(as.search);
        }
    } else {
        stock_add_screen_close();
    }
}

void stock_add_screen_close(void)
{
    if (!as.open) {
        return;
    }
    as.open = false;
    if (as.search != nullptr) {
        stock_search_discard(as.search);
    }
    lv_timer_pause(as.poll);
    lv_obj_set_hidden(as.root, true);
    if (as.visibility != nullptr) {
        as.visibility(false);
    }
}

bool stock_add_screen_is_open(void)
{
    return as.open;
}
