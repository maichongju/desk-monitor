/* The city, a smaller screen of Settings: type a name, tap the check key, tap one of up to three matches. The search runs
 * off the UI task. */
#include "settings_blocks.h"

#include <string.h>

#include "keyboard.h"
#include "settings_view.h"
#include "text.h"
#include "text_field.h"

constexpr int FIELD_W = 300;             /* beside the matches */
constexpr int FIELD_WIDE_W = 420;        /* beside a message */
constexpr int MESSAGE_GAP = 24;
constexpr int MESSAGE_Y = 44;            /* all from the top of the grid */
constexpr int KEYBOARD_Y = 81;
constexpr int MATCH_PAD = 19;
constexpr int MATCH_NAME_Y = 31;
constexpr int MATCH_REST_Y = 58;

static struct {
    city_search_t *search;
    char           text[GEOCODE_QUERY_MAX + 1];
    size_t         len;
    place_info_t   match[GEOCODE_MAX_RESULTS];
    size_t         matches;
    text_field_t   field;
    lv_obj_t      *beside;               /* the matches or the message */
    keyboard_t     board;
} ci;

/* ---- the row over the keyboard ---- */

static layout_rect_t place_match(size_t i)
{
    constexpr int X = GRID_MARGIN + FIELD_W + GRID_TILE_GAP;
    constexpr int W = (GRID_RIGHT - X - (GEOCODE_MAX_RESULTS - 1) * GRID_TILE_GAP) / GEOCODE_MAX_RESULTS;
    return (layout_rect_t){(int16_t)(X + (int)i * (W + GRID_TILE_GAP)), GRID_TOP, W, TEXT_FIELD_H};
}

static void chosen(lv_event_t *e)
{
    place_info_t place = ci.match[(intptr_t)lv_event_get_user_data(e)];
    settings_t *s = settings_shown();
    uint32_t now = lv_tick_get();
    settings_screen_close();
    settings_set_place(s, &place, now);
    settings_set(s, "loc.auto", 0, now);   /* picked by hand */
}

static void add_match(size_t i)
{
    layout_rect_t at = place_match(i);
    char rest[PLACE_NAME_MAX * 2 + 4];
    settings_view_place_rest(rest, sizeof rest, &ci.match[i]);
    settings_blocks_add(at, GRID_TILE_RADIUS);
    lv_obj_t *tile = lv_obj_create(ci.beside);
    lv_obj_remove_style_all(tile);
    lv_obj_set_scrollable(tile, false);
    lv_obj_set_pos(tile, at.x, at.y);
    lv_obj_set_size(tile, at.w, at.h);
    lv_obj_add_event_cb(tile, chosen, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    lv_obj_t *name = text_create(tile, STYLE_BODY, STYLE_TEXT, ci.match[i].place.name);
    text_place(name, MATCH_PAD, MATCH_NAME_Y, LV_TEXT_ALIGN_LEFT);
    text_limit(name, at.w - 2 * MATCH_PAD);
    lv_obj_t *line = text_create(tile, STYLE_LABEL, STYLE_QUIET, rest);
    text_place(line, MATCH_PAD, MATCH_REST_Y, LV_TEXT_ALIGN_LEFT);
    text_limit(line, at.w - 2 * MATCH_PAD);
}

/* The matches, or `message` when there are none. */
static void show_row(const char *message, bool warn)
{
    layout_rect_t field = {GRID_MARGIN, GRID_TOP, ci.matches > 0 ? FIELD_W : FIELD_WIDE_W, TEXT_FIELD_H};
    settings_blocks_start();
    settings_blocks_add(field, GRID_BLOCK_RADIUS);
    text_field_set_place(&ci.field, field);
    text_field_show(&ci.field, ci.text, false, true);
    lv_obj_clean(ci.beside);
    for (size_t i = 0; i < ci.matches; i++) {
        add_match(i);
    }
    if (ci.matches == 0) {
        text_place(text_create(ci.beside, STYLE_BODY, warn ? STYLE_WARNING : STYLE_QUIET, message),
                   field.x + field.w + MESSAGE_GAP, field.y + MESSAGE_Y, LV_TEXT_ALIGN_LEFT);
    }
    settings_blocks_show();
}

static void show_message(const char *message, bool warn)
{
    ci.matches = 0;
    show_row(message, warn);
}

/* ---- typing ---- */

static void type_char(char c)
{
    if (ci.len >= GEOCODE_QUERY_MAX || (c == ' ' && (ci.len == 0 || ci.text[ci.len - 1] == ' '))) {
        return;
    }
    ci.text[ci.len++] = c;
    ci.text[ci.len] = '\0';
}

/* A capital starts every word, as in "New York". */
static void edited(void)
{
    char last = ci.len > 0 ? ci.text[ci.len - 1] : ' ';
    show_message("Type a city, then tap the tick.", false);
    keyboard_set_shift(&ci.board, last == ' ' || last == '-');
}

static void on_char(char c, void *user)
{
    (void)user;
    type_char(c);
    edited();
}

static void on_back(void *user)
{
    (void)user;
    if (ci.len > 0) {
        ci.text[--ci.len] = '\0';
        edited();
    }
}

static void on_go(void *user)
{
    (void)user;
    if (ci.len > 0 && city_search_start(ci.search, ci.text)) {
        keyboard_set_busy(&ci.board, true);
        show_message("Searching...", false);
    }
}

/* ---- the screen ---- */

static void refresh(void)
{
    geocode_status_t status;
    size_t n;
    if (!city_search_take(ci.search, ci.match, GEOCODE_MAX_RESULTS, &n, &status)) {
        return;
    }
    keyboard_set_busy(&ci.board, false);
    switch (status) {
    case GEOCODE_OK:
        ci.matches = n;
        show_row("", false);
        break;
    case GEOCODE_NO_MATCH:
    case GEOCODE_BAD_QUERY:
        show_message("No place found. Check the spelling.", false);
        break;
    case GEOCODE_NETWORK:
        show_message("No connection. Try again.", true);
        break;
    default:
        show_message("The search did not work. Try again.", true);
        break;
    }
}

static void closed(void)
{
    city_search_discard(ci.search);
}

void settings_city_open(city_search_t *search, const char *typed)
{
    static const settings_screen_t SCREEN = {.refresh = refresh, .closed = closed};
    lv_obj_t *page = settings_screen_open("City", &SCREEN);
    ci.search = search;
    ci.text[0] = '\0';
    ci.len = 0;
    city_search_discard(search);   /* an answer left over from an earlier visit is not this one's */
    text_field_create(&ci.field, page, (layout_rect_t){GRID_MARGIN, GRID_TOP, FIELD_WIDE_W, TEXT_FIELD_H}, ICON_PIN, nullptr, false);
    ci.beside = lv_obj_create(page);
    lv_obj_remove_style_all(ci.beside);
    lv_obj_set_clickable(ci.beside, false);
    lv_obj_set_scrollable(ci.beside, false);
    lv_obj_set_size(ci.beside, LAYOUT_SCREEN_W, GRID_TOP + TEXT_FIELD_H);
    keyboard_build(&ci.board, page, GRID_MARGIN, GRID_TOP + KEYBOARD_Y,
                   &(keyboard_cfg_t){.on_char = on_char, .on_back = on_back, .on_go = on_go});
    for (const char *p = typed; p != nullptr && *p != '\0'; p++) {
        type_char(*p);
    }
    edited();
    on_go(nullptr);
}
