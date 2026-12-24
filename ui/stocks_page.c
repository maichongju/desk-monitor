/* The Stocks page: the chosen stock at the left (stocks_detail.c), the list at the right (stocks_list.c), and the two screens that take the
 * page's place, "Edit stocks" and "Add stock". */
#include "stocks_page.h"

#include <stdio.h>
#include <string.h>

#include "clockfmt.h"
#include "pages.h"
#include "shell.h"
#include "state_view.h"
#include "stocks_blocks.h"
#include "text.h"

constexpr int ADD_PLUS_Y = 10;       /* "+ Add stock", from the middle of the tile */
constexpr int ADD_TEXT_Y = 8;
constexpr int ADD_GAP = 8;

typedef enum : uint8_t { SHOW_PAGE, SHOW_EDIT, SHOW_ADD, SHOW_ADD_FROM_EDIT } show_t;

/* What the page was last filled from. */
typedef struct {
    stock_view_state_t state;
    stock_span_t       span;
    uint16_t           version;
    bool               extended, use24;
    bool               bar;       /* the title bar stands over the page */
    uint8_t            count;
    char               list[STOCKS_MAX][STOCK_SYMBOL_MAX];
    char               chosen[STOCK_SYMBOL_MAX];
} shown_t;

static struct {
    stocks_canvas_t c;
    show_t          show;
    bool            built;
    char            chosen[STOCK_SYMBOL_MAX];   /* by name, so it stays when the list is put in another order */
    stock_span_t    span;                       /* stays when another stock is chosen */
    shown_t         shown;
    uint32_t        since;                      /* when the page came on screen */
    uint32_t        now_ms;                     /* of the last refresh */
    uint16_t        version;                    /* of `rec` */
    bool            have, attention;
    stocks_select_fn_t select_fn;
    void              *select_user;
    const store_t     *store;
    stocks_rec_t       rec;                     /* 13 KB: off the stack */
} sp;

/* ---- helpers for all the pieces ---- */

void stocks_clear(stocks_canvas_t *c)
{
    lv_obj_clean(c->page);
    c->count = 0;
}

void stocks_block(stocks_canvas_t *c, layout_rect_t at, block_look_t look, int radius, bool dim)
{
    LV_ASSERT_MSG(c->count < BLOCK_MAX, "too many blocks on the Stocks page");
    c->blocks[c->count++] = (block_t){.at = at, .look = look, .radius = (uint8_t)radius, .dim = dim};
}

void stocks_shape(stocks_canvas_t *c, int x, int y, int w, int h)
{
    LV_ASSERT_MSG(c->count < BLOCK_MAX, "too many loading shapes");
    c->blocks[c->count++] = state_view_shape(x, y, w, h, false);
}

void stocks_show_blocks(stocks_canvas_t *c)
{
    block_page_set(c->page, c->blocks, (size_t)c->count);
}

bool stocks_hit(layout_rect_t at, lv_point_t p)
{
    return p.x >= at.x && p.x < at.x + at.w && p.y >= at.y && p.y < at.y + at.h;
}

layout_rect_t stocks_cell(layout_rect_t room, int i, int n, bool downwards)
{
    int all = (downwards ? room.h : room.w) + GRID_TILE_GAP;
    int from = all * i / n, size = all * (i + 1) / n - from - GRID_TILE_GAP;
    if (downwards) {
        return (layout_rect_t){room.x, (int16_t)(room.y + from), room.w, (int16_t)size};
    }
    return (layout_rect_t){(int16_t)(room.x + from), room.y, (int16_t)size, room.h};
}

void stocks_add_words(lv_obj_t *parent, layout_rect_t at, bool old)
{
    static const char WORDS[] = "Add stock";
    lv_color_t color = old ? style_dim(STYLE_QUIET, STYLE_BACKGROUND) : STYLE_QUIET;
    int plus = text_width(STYLE_TITLE, "+"), middle = at.y + at.h / 2;
    int x = at.x + (at.w - plus - ADD_GAP - text_width(STYLE_BODY, WORDS)) / 2;
    text_place(text_create(parent, STYLE_TITLE, color, "+"), x, middle + ADD_PLUS_Y, LV_TEXT_ALIGN_LEFT);
    text_place(text_create(parent, STYLE_BODY, color, WORDS), x + plus + ADD_GAP, middle + ADD_TEXT_Y, LV_TEXT_ALIGN_LEFT);
}

bool stocks_on_list(const settings_t *settings, const char *symbol)
{
    for (int i = 0; i < settings_watch_count(settings); i++) {
        if (strcmp(settings_watch_symbol(settings, i), symbol) == 0) {
            return true;
        }
    }
    return false;
}

static bool on_page(void)
{
    return sp.shown.state == STOCK_VIEW_READY || sp.shown.state == STOCK_VIEW_OLD || sp.shown.state == STOCK_VIEW_LOADING;
}

/* ---- the page itself ---- */

static void open_add(const char *typed);

static void empty_clicked(lv_event_t *e)
{
    (void)e;
    open_add(nullptr);
}

static void build_message(void)
{
    static const state_view_message_t EMPTY = {.sentence = "No stocks yet", .hint = "Add up to eight, from the US or Toronto.",
                                               .button = "Add stock", .on_click = empty_clicked};
    static const state_view_message_t NO_WIFI = {
        .sentence = "No Wi-Fi", .hint = "The prices come by themselves once the Wi-Fi is back.", .icon = ICON_WIFI};
    static const state_view_message_t NO_ANSWER = {
        .sentence = "No prices yet", .hint = "The price service does not answer. It is asked again by itself.", .icon = ICON_CLOCK};
    state_view_message_t message = sp.shown.state == STOCK_VIEW_EMPTY ? EMPTY : sp.shown.state == STOCK_VIEW_NO_WIFI ? NO_WIFI : NO_ANSWER;
    message.at = layout_grid(sp.c.bar)->page;
    stocks_block(&sp.c, message.at, BLOCK_NORMAL, GRID_BLOCK_RADIUS, false);
    (void)state_view_message(sp.c.page, &message);
}

static void build_page(void)
{
    stocks_clear(&sp.c);
    sp.c.bar = sp.shown.bar;
    if (!on_page()) {
        build_message();
        stocks_show_blocks(&sp.c);
        return;
    }
    bool loading = sp.shown.state == STOCK_VIEW_LOADING, old = sp.shown.state == STOCK_VIEW_OLD;
    stocks_detail_build(&sp.c, loading, old);
    stocks_list_build(&sp.c, sp.shown.list, sp.shown.count, loading, old);
    if (loading) {
        stocks_detail_shapes(&sp.c);
    }
}

static void fill_page(void)
{
    stocks_detail_choose(&sp.c, sp.span);
    stocks_list_choose(&sp.c, sp.chosen);
    stocks_show_blocks(&sp.c);
    stocks_detail_refresh(sp.chosen, stock_view_quote(&sp.rec, sp.chosen), &sp.rec.history, sp.span, sp.shown.extended, sp.shown.use24);
    stocks_list_refresh(&sp.rec, sp.shown.extended);
}

static void show_page(const shown_t *s)
{
    bool same_layout = sp.built && s->bar == sp.shown.bar && s->state == sp.shown.state && s->count == sp.shown.count &&
                       memcmp(s->list, sp.shown.list, sizeof s->list) == 0;
    sp.shown = *s;
    if (!same_layout) {
        build_page();
        sp.built = true;
    }
    if (on_page()) {
        fill_page();
    }
}

/* ---- what it shows ---- */

static void read_record(uint32_t now_ms)
{
    store_info_t info = {};
    if (sp.store != nullptr && store_info(sp.store, STORE_STOCKS, now_ms, &info) && info.src != SRC_NONE &&
        (!sp.have || info.version != sp.version)) {
        sp.have = store_read(sp.store, STORE_STOCKS, &sp.rec, sizeof sp.rec, now_ms, &info);
        sp.version = info.version;
    }
}

static void choose(const char *symbol)
{
    if (strcmp(sp.chosen, symbol) == 0) {
        return;
    }
    snprintf(sp.chosen, sizeof sp.chosen, "%s", symbol);
    if (sp.select_fn != nullptr && symbol[0] != '\0') {
        sp.select_fn(sp.chosen, sp.select_user);
    }
}

static shown_t wanted(uint32_t now_ms, store_info_t *info)
{
    const settings_t *settings = sp.c.settings;
    shown_t s = {};
    s.count = (uint8_t)settings_watch_count(settings);
    bool quoted = false;
    for (int i = 0; i < s.count; i++) {
        snprintf(s.list[i], sizeof s.list[i], "%s", settings_watch_symbol(settings, i));
        quoted = quoted || stock_view_quote(&sp.rec, s.list[i]) != nullptr;
    }
    if (sp.store != nullptr) {
        (void)store_info(sp.store, STORE_STOCKS, now_ms, info);
    }
    s.bar = shell_bar_on(PAGE_STOCKS);
    s.state = stock_view_state(s.count, quoted, info->freshness, shell_wifi_lost(), now_ms - sp.since);
    s.version = sp.version;
    s.span = sp.span;
    s.extended = settings->v.st_ext != 0;
    s.use24 = settings->v.time_fmt != TIME_FMT_12H;
    snprintf(s.chosen, sizeof s.chosen, "%s", sp.chosen);
    return s;
}

/* Shows a change of the owner's at once, not at the next refresh. */
static void show_now(void)
{
    store_info_t info = {};
    read_record(sp.now_ms);
    if (!stocks_on_list(sp.c.settings, sp.chosen)) {
        choose(settings_watch_count(sp.c.settings) > 0 ? settings_watch_symbol(sp.c.settings, 0) : "");
        read_record(sp.now_ms);   /* the closes of the new stock can be there already */
    }
    shown_t s = wanted(sp.now_ms, &info);
    show_page(&s);
}

/* ---- "Edit stocks" and "Add stock" ---- */

static void leave_screen(void);

static void show_edit(void)
{
    sp.show = SHOW_EDIT;
    sp.c.bar = true;
    shell_bar_subpage("Edit stocks", leave_screen);
    shell_bar_subpage_note("The first four show on Home");
    stock_edit_screen_show(&sp.rec);
}

static void show_the_page(void)
{
    sp.show = SHOW_PAGE;
    sp.built = false;
    shell_bar_subpage(nullptr, nullptr);
    show_now();
}

static void leave_screen(void)
{
    if (sp.show == SHOW_ADD || sp.show == SHOW_ADD_FROM_EDIT) {
        if (stock_add_screen_back()) {
            return;
        }
        stock_add_screen_close();
        if (sp.show == SHOW_ADD_FROM_EDIT) {
            show_edit();
            return;
        }
    }
    show_the_page();
}

/* The new stock is saved as the last one and becomes the chosen one. */
static void added(const char *symbol, const char *name)
{
    bool from_edit = sp.show == SHOW_ADD_FROM_EDIT;
    stock_add_screen_close();
    if (!from_edit) {
        stock_edit_screen_begin(&sp.c);
    }
    stock_edit_screen_add(symbol, name);
    choose(symbol);
    if (from_edit) {
        show_edit();
    } else {
        show_the_page();
    }
}

static void open_add(const char *typed)
{
    sp.show = sp.show == SHOW_EDIT ? SHOW_ADD_FROM_EDIT : SHOW_ADD;
    sp.c.bar = true;
    shell_bar_subpage("Add stock", leave_screen);
    stock_add_screen_open(&sp.c, typed, added);
}

static void open_edit(void)
{
    stock_edit_screen_begin(&sp.c);
    show_edit();
}

/* ---- touches ---- */

static void clicked(lv_event_t *e)
{
    (void)e;
    lv_point_t p;
    lv_indev_get_point(lv_indev_active(), &p);
    if (sp.show == SHOW_EDIT) {
        if (stock_edit_screen_add_hit(p)) {
            open_add(nullptr);
        }
        return;
    }
    if (sp.show != SHOW_PAGE) {
        stock_add_screen_clicked(p);
        return;
    }
    if (!sp.built || !on_page()) {
        return;
    }
    int span = stocks_detail_hit(p), tile = stocks_list_hit(p);
    if (span >= 0) {
        sp.span = (stock_span_t)span;
        show_now();
    } else if (tile == sp.shown.count) {
        open_add(nullptr);
    } else if (tile >= 0) {
        stocks_page_select(tile);
    }
}

static void held(lv_event_t *e)
{
    (void)e;
    lv_point_t p;
    lv_indev_get_point(lv_indev_active(), &p);
    int tile = sp.show == SHOW_PAGE && sp.built && on_page() ? stocks_list_hit(p) : -1;
    if (tile >= 0 && tile < sp.shown.count) {
        lv_indev_wait_release(lv_indev_active());   /* lifting the finger is not a tap on what is there now */
        open_edit();
    }
}

/* ---- the public part ---- */

void stocks_page_build(lv_obj_t *tile, settings_t *settings)
{
    sp.c.settings = settings;
    sp.c.page = block_page_create(tile);
    LV_ASSERT_MSG(sp.c.page != nullptr, "no memory for the Stocks page");
    lv_obj_set_clickable(sp.c.page, true);
    lv_obj_add_event_cb(sp.c.page, clicked, LV_EVENT_CLICKED, nullptr);
    lv_obj_add_event_cb(sp.c.page, held, LV_EVENT_LONG_PRESSED, nullptr);
}

void stocks_page_refresh(const store_t *store, uint32_t now_ms)
{
    if (sp.c.page == nullptr) {
        return;
    }
    sp.store = store;
    sp.now_ms = now_ms;
    if (sp.show != SHOW_PAGE && shell_page() != PAGE_STOCKS) {   /* left by way of Settings */
        if (sp.show != SHOW_EDIT) {
            stock_add_screen_close();
        }
        show_the_page();
    }
    if (!lv_obj_is_visible(sp.c.page)) {
        sp.since = now_ms;
    }
    read_record(now_ms);
    if (sp.show == SHOW_PAGE && !stocks_on_list(sp.c.settings, sp.chosen)) {   /* not while Undo can bring it back */
        choose(settings_watch_count(sp.c.settings) > 0 ? settings_watch_symbol(sp.c.settings, 0) : "");
    }
    store_info_t info = {};
    shown_t s = wanted(now_ms, &info);
    sp.attention = s.state == STOCK_VIEW_OLD || s.state == STOCK_VIEW_NO_WIFI || s.state == STOCK_VIEW_NO_ANSWER;
    if (sp.show == SHOW_PAGE) {   /* also while hidden: the bar over the page depends on it */
        char note[40] = "";
        bool no_wifi = shell_wifi_lost();
        if (s.state == STOCK_VIEW_OLD || (s.state == STOCK_VIEW_READY && no_wifi)) {
            clockfmt_old_note(note, sizeof note, info.age_ms, no_wifi);
        }
        shell_bar_note(PAGE_STOCKS, note, true);
    }
    if (sp.show == SHOW_PAGE && sp.built && on_page()) {
        stocks_detail_step();
    }
    if (sp.built && !lv_obj_is_visible(sp.c.page) && (sp.show != SHOW_PAGE || s.bar == sp.shown.bar)) {
        return;   /* it is brought up to date when it comes on screen */
    }
    if (sp.show == SHOW_EDIT) {
        stock_edit_screen_refresh(&sp.rec);
    }
    if (sp.show != SHOW_PAGE) {
        return;
    }
    if (!sp.built || memcmp(&s, &sp.shown, sizeof s) != 0) {
        show_page(&s);
    }
}

bool stocks_page_attention(void)
{
    return sp.attention;
}

void stocks_page_on_select(stocks_select_fn_t fn, void *user)
{
    sp.select_fn = fn;
    sp.select_user = user;
    if (fn != nullptr && sp.chosen[0] != '\0') {
        fn(sp.chosen, user);
    }
}

void stocks_page_set_search(stock_search_t *search)
{
    stock_add_screen_set_search(search);
}

void stocks_page_edit(bool on)
{
    if (on) {
        open_edit();
    } else if (sp.show != SHOW_PAGE) {
        show_the_page();
    }
}

void stocks_page_open_add(const char *typed)
{
    open_add(typed);
}

void stocks_page_select(int index)
{
    if (index >= 0 && index < settings_watch_count(sp.c.settings)) {
        choose(settings_watch_symbol(sp.c.settings, index));
        show_now();
    }
}
