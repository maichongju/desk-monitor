/* The frame of the Settings page: the names at the left, the pane at the right, whose turn it is, and the one timer. The rows
 * of the categories and the smaller screens are in the files of settings_blocks.h. */
#include "settings_page.h"

#include "printer_blocks.h"
#include "settings_blocks.h"
#include "shell.h"
#include "text.h"

constexpr uint32_t REFRESH_MS = 100;
constexpr int BLOCKS_MAX = 4;

/* The names, from the edge of their block. The box ends before the rounded corners, which it cannot follow. */
constexpr int NAMES_CUT = 4;
constexpr int NAMES_PAD_X = 11;
constexpr int NAMES_PAD_Y = 9;

/* The rows of a pane. */
constexpr int PANE_PAD_X = 29;
constexpr int PANE_PAD_Y = 17;
constexpr int PANE_CUT = 1;
constexpr int ROW_STEP = 68;

static const struct {
    const char            *name;
    icon_t                 icon;
    const settings_pane_t *pane;
} CATEGORIES[SETTINGS_CATEGORY_COUNT] = {
    [SETTINGS_WIFI]    = {"Wi-Fi", ICON_WIFI, &SETTINGS_PANE_WIFI},
    [SETTINGS_DISPLAY] = {"Display", ICON_SUNUV, &SETTINGS_PANE_DISPLAY},
    [SETTINGS_TIME]    = {"Time and place", ICON_PIN, &SETTINGS_PANE_TIME},
    [SETTINGS_UNITS]   = {"Units", ICON_TEMP, &SETTINGS_PANE_UNITS},
    [SETTINGS_HOME]    = {"Home", ICON_HOME, &SETTINGS_PANE_HOME},
    [SETTINGS_STOCKS]  = {"Stocks", ICON_TREND, &SETTINGS_PANE_STOCKS},
    [SETTINGS_FLIGHTS] = {"Flights", ICON_PLANE, &SETTINGS_PANE_FLIGHTS},
    [SETTINGS_PAGES]   = {"Pages", ICON_PAGES, &SETTINGS_PANE_PAGES},
    [SETTINGS_PC]      = {"PC", ICON_PC, &SETTINGS_PANE_PC},
    [SETTINGS_PRINTER] = {"Printer", ICON_PRINTER, &SETTINGS_PANE_PRINTER},
    [SETTINGS_ABOUT]   = {"About", ICON_INFO, &SETTINGS_PANE_ABOUT},
    [SETTINGS_DEVELOPER] = {"Developer", ICON_CODE, &SETTINGS_PANE_DEVELOPER},
};

static struct {
    settings_t              *settings;
    lv_obj_t                *page, *names, *pane;   /* the last two are nullptr while a smaller screen has the page */
    lv_obj_t                *rows[SETTINGS_CATEGORY_COUNT];
    lv_timer_t              *timer;
    settings_category_t      category;
    const settings_screen_t *screen;
    const char              *title;
    bool                     open, redraw;
    int                      names_y, pane_y;       /* how far they are scrolled, while a screen has the page */
    block_t                  blocks[BLOCKS_MAX];
    size_t                   block_count;
} sp;

settings_t *settings_shown(void)
{
    return sp.settings;
}

bool settings_use24(void)
{
    return sp.settings->v.time_fmt != TIME_FMT_12H;
}

static const settings_pane_t *pane_now(void)
{
    return CATEGORIES[sp.category].pane;
}

/* ---- blocks ---- */

void settings_blocks_start(void)
{
    sp.block_count = 0;
}

void settings_blocks_add(layout_rect_t at, int radius)
{
    LV_ASSERT_MSG(sp.block_count < BLOCKS_MAX, "too many blocks on the Settings page");
    sp.blocks[sp.block_count++] = (block_t){.at = at, .look = BLOCK_NORMAL, .radius = (uint8_t)radius};
}

void settings_blocks_show(void)
{
    block_page_set(sp.page, sp.blocks, sp.block_count);
}

/* ---- the pane and its rows ---- */

static void build_pane(void)
{
    int y = lv_obj_get_scroll_y(sp.pane);
    sp.redraw = false;
    lv_obj_clean(sp.pane);
    pane_now()->build(sp.pane);
    lv_obj_update_layout(sp.pane);
    lv_obj_scroll_to_y(sp.pane, y, LV_ANIM_OFF);
}

void settings_pane_redraw(void)
{
    sp.redraw = true;
    lv_timer_ready(sp.timer);
}

lv_obj_t *settings_row(lv_obj_t *pane, const char *name, const char *note)
{
    constexpr layout_rect_t AT = GRID_SETTINGS_CONTROLS;
    int i = (int)lv_obj_get_child_count(pane);
    lv_obj_t *row = controls_row(pane, AT.w - 2 * PANE_PAD_X, name, note);
    lv_obj_set_y(row, i * ROW_STEP);
    return row;
}

lv_obj_t *settings_button(lv_obj_t *row, controls_look_t look, int icon, const char *text, lv_event_cb_t clicked)
{
    lv_obj_t *button = controls_button(controls_row_slot(row), look, icon, text);
    if (clicked != nullptr) {
        lv_obj_add_event_cb(button, clicked, LV_EVENT_CLICKED, nullptr);
    }
    return button;
}

lv_obj_t *settings_value(lv_obj_t *row, const char *text)
{
    return text_create(controls_row_slot(row), STYLE_BODY, STYLE_QUIET, text);
}

void settings_ask_row(lv_obj_t *pane, const char *question, const char *note, const char *answer, lv_event_cb_t cancelled,
                      lv_event_cb_t answered)
{
    lv_obj_t *row = settings_row(pane, question, note);
    (void)settings_button(row, CONTROLS_NORMAL, CONTROLS_NO_ICON, "Cancel", cancelled);
    (void)settings_button(row, CONTROLS_DANGER_SURE, CONTROLS_NO_ICON, answer, answered);
}

/* ---- the names ---- */

/* A box that scrolls up and down, without a bar. */
static lv_obj_t *scroll_box(layout_rect_t at, int cut, int pad_x, int pad_y)
{
    lv_obj_t *box = lv_obj_create(sp.page);
    lv_obj_remove_style_all(box);
    lv_obj_set_pos(box, at.x, at.y + cut);
    lv_obj_set_size(box, at.w, at.h - 2 * cut);
    lv_obj_set_style_pad_hor(box, pad_x, 0);
    lv_obj_set_style_pad_ver(box, pad_y - cut, 0);
    lv_obj_set_scroll_dir(box, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(box, LV_SCROLLBAR_MODE_OFF);
    return box;
}

static void choose(settings_category_t category)
{
    if (pane_now()->leave != nullptr) {
        pane_now()->leave();
    }
    sp.category = category;
    if (pane_now()->enter != nullptr) {
        pane_now()->enter();
    }
    if (sp.pane == nullptr) {
        return;
    }
    for (int i = 0; i < SETTINGS_CATEGORY_COUNT; i++) {
        controls_list_row_set_chosen(sp.rows[i], i == category);
    }
    lv_obj_scroll_to_y(sp.pane, 0, LV_ANIM_OFF);
    build_pane();
}

static void name_clicked(lv_event_t *e)
{
    settings_category_t category = (settings_category_t)(intptr_t)lv_event_get_user_data(e);
    if (category != sp.category) {
        choose(category);
    }
}

static void build_names(void)
{
    constexpr layout_rect_t AT = GRID_SETTINGS_NAMES;
    sp.names = scroll_box(AT, NAMES_CUT, NAMES_PAD_X, NAMES_PAD_Y);
    for (int i = 0; i < SETTINGS_CATEGORY_COUNT; i++) {
        lv_obj_t *row = controls_list_row(sp.names, AT.w - 2 * NAMES_PAD_X, GRID_SETTINGS_NAME_H, (int)CATEGORIES[i].icon,
                                          CATEGORIES[i].name);
        lv_obj_set_y(row, i * GRID_SETTINGS_NAME_H);
        lv_obj_add_event_cb(row, name_clicked, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        controls_list_row_set_chosen(row, i == sp.category);
        sp.rows[i] = row;
    }
}

static void show_names_and_pane(void)
{
    lv_obj_clean(sp.page);
    settings_blocks_start();
    settings_blocks_add(GRID_SETTINGS_NAMES, GRID_BLOCK_RADIUS);
    settings_blocks_add(GRID_SETTINGS_CONTROLS, GRID_BLOCK_RADIUS);
    settings_blocks_show();
    build_names();
    sp.pane = scroll_box(GRID_SETTINGS_CONTROLS, PANE_CUT, PANE_PAD_X, PANE_PAD_Y);
    build_pane();
    lv_obj_update_layout(sp.page);
    lv_obj_scroll_to_y(sp.names, sp.names_y, LV_ANIM_OFF);
    lv_obj_scroll_to_y(sp.pane, sp.pane_y, LV_ANIM_OFF);
}

/* ---- the smaller screens ---- */

static void end_screen(void)
{
    const settings_screen_t *screen = sp.screen;
    sp.screen = nullptr;
    if (screen != nullptr && screen->closed != nullptr) {
        screen->closed();
    }
}

lv_obj_t *settings_screen_open(const char *title, const settings_screen_t *screen)
{
    end_screen();
    if (sp.pane != nullptr) {
        sp.names_y = lv_obj_get_scroll_y(sp.names);
        sp.pane_y = lv_obj_get_scroll_y(sp.pane);
    }
    sp.names = sp.pane = nullptr;
    sp.screen = screen;
    sp.title = title;
    lv_obj_clean(sp.page);
    settings_blocks_start();
    shell_bar_settings(title, nullptr, settings_screen_close);
    return sp.page;
}

void settings_screen_close(void)
{
    if (sp.screen != nullptr) {
        end_screen();
        shell_bar_settings(nullptr, nullptr, nullptr);
        show_names_and_pane();
    }
}

void settings_screen_note(const char *text)
{
    shell_bar_settings(sp.title, text, settings_screen_close);
}

/* ---- the timer and changed settings ---- */

static void refresh_cb(lv_timer_t *timer)
{
    (void)timer;
    if (sp.screen != nullptr) {
        if (sp.screen->refresh != nullptr) {
            sp.screen->refresh();
        }
        return;
    }
    if (pane_now()->refresh != nullptr) {
        pane_now()->refresh();
    }
    if (sp.pane != nullptr && sp.redraw && !lv_obj_is_scrolling(sp.pane)) {   /* never under a moving finger */
        build_pane();
    }
}

static void on_setting(const char *key, void *user)
{
    (void)user;
    if (sp.open && sp.pane != nullptr && pane_now()->changed != nullptr) {
        pane_now()->changed(key);
    }
}

/* ---- public ---- */

lv_obj_t *settings_page_build(lv_obj_t *parent, settings_t *settings)
{
    sp.settings = settings;
    sp.page = block_page_create(parent);
    LV_ASSERT_MSG(sp.page != nullptr, "no memory for the Settings page");
    lv_obj_set_clickable(sp.page, true);   /* nothing behind it is touched */
    sp.timer = lv_timer_create(refresh_cb, REFRESH_MS, nullptr);
    lv_timer_pause(sp.timer);
    settings_subscribe(settings, on_setting, nullptr);
    return sp.page;
}

bool settings_page_code_shown(void)
{
    bool pairing = settings_pc_code_shown(), printer = printer_setup_screen_code_shown();   /* both close an old window */
    return pairing || printer;
}

void settings_page_open(void)
{
    settings_page_close();
    sp.open = true;
    sp.names_y = sp.pane_y = 0;
    choose(SETTINGS_WIFI);
    show_names_and_pane();
    lv_timer_resume(sp.timer);
}

void settings_page_close(void)
{
    if (!sp.open) {
        return;
    }
    sp.open = sp.redraw = false;
    end_screen();
    shell_bar_settings(nullptr, nullptr, nullptr);
    if (pane_now()->leave != nullptr) {
        pane_now()->leave();
    }
    lv_timer_pause(sp.timer);
    lv_obj_clean(sp.page);
    sp.names = sp.pane = nullptr;
    sp.category = SETTINGS_WIFI;
}

void settings_page_select(int category)
{
    if (sp.pane != nullptr && category >= 0 && category < SETTINGS_CATEGORY_COUNT) {
        choose((settings_category_t)category);
        lv_obj_scroll_to_view(sp.rows[category], LV_ANIM_OFF);
    }
}
