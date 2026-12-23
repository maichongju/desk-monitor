#define LOG_TAG "allpages"

#include "all_pages_screen.h"

#include <stdio.h>

#include "all_pages.h"
#include "base/logger.h"
#include "block.h"
#include "layout.h"
#include "lvgl_private.h"   /* lv_inv_area(): to drop areas not drawn yet */
#include "menu.h"
#include "slide.h"
#include "style.h"
#include "text.h"

static_assert(ALL_PAGES_WIDTH == LAYOUT_SCREEN_W && ALL_PAGES_HEIGHT == LAYOUT_SCREEN_H, "the screen it covers");

constexpr int EDGE = 40;                  /* a swipe up that starts this close to the bottom opens it */
constexpr int PULL = 40;                  /* a drag this long opens or closes it */
constexpr int SIDEWAYS = 10;              /* a drag that goes this far sideways, and farther than up, is a page swipe */
constexpr uint32_t OPEN_MS = 240;         /* as the pull-down menu */
constexpr uint32_t CLOSE_MS = 180;
constexpr uint32_t UNDER_QUIET_MS = 200;   /* without a touch, before the page under it is drawn ahead */
constexpr uint32_t UNDER_AGE_MS = 10'000;   /* and drawn again when older */
constexpr int ICON_AT_X = (ALL_PAGES_TILE_W - STYLE_ICON_72) / 2;
constexpr int CONTENT_H = 72 + 12 + 36;     /* the icon, the gap and the name, in the middle of a tile */

typedef enum : uint8_t { AT_REST, ASKED, MOVING } motion_t;   /* ASKED: all_pages_screen_frame() has to start it */

/* One tile's ground, drawn once and shared by every tile that looks so. */
typedef struct {
    uint8_t       *pixels;
    lv_image_dsc_t image;
} ground_t;

static struct {
    settings_t                *settings;
    const all_pages_actions_t *actions;
    lv_obj_t                  *parent;
    lv_obj_t                  *panel;      /* the whole screen, scrolls; nullptr while closed */
    lv_obj_t                  *row[ALL_PAGES_ROWS_MAX];
    lv_obj_t                  *dot[ALL_PAGES_MAX];
    all_pages_tile_t           tile[ALL_PAGES_MAX];
    all_pages_grid_t           grid;
    ground_t                   ground[2];  /* plain, and the page one came from */
    int                        examples;
    page_id_t                  here;
    all_pages_dots_t           dots;
    bool                       open;       /* or opening */
    motion_t                   motion;
    const hal_slide_t         *slide;
    bool                       by_pictures;   /* this motion */
    /* the page under it, drawn ahead into the menu's picture so that closing starts at once */
    bool                       under;
    uint32_t                   under_at;
    /* pictures of the rows, while it scrolls */
    bool                       lent;       /* the page slide's pictures are ours */
    lv_draw_buf_t             *pictures[ALL_PAGES_PICTURES];
    uint32_t                   drawn;      /* a bit for every row whose picture is as it looks */
    bool                       scrolling;
    int32_t                    shown_y;
    /* the finger */
    lv_indev_t                *indev;
    lv_point_t                 from;
    bool                       may_open, may_close;
} ap;

static page_id_t page_of(const all_pages_tile_t *t)
{
    return t->kind == ALL_PAGES_HOME ? PAGE_HOME : t->kind == ALL_PAGES_PAGE ? page_of_setting((settings_page_t)t->index) : PAGE_COUNT;
}

/* ---- the pictures of the rows ---- */

static void give_back(void)
{
    if (ap.lent) {
        slide_return();
        ap.lent = false;
    }
    ap.drawn = 0;
}

/* Where the rows are drawn: the menu's picture and, past its two rows, those of the page slide. False when the grid
 * cannot be scrolled that way. */
static bool have_pictures(void)
{
    if (ap.slide == nullptr || ap.slide->bands == nullptr || ap.grid.tile_h != ALL_PAGES_TILE_SHORT) {
        return false;
    }
    ap.pictures[0] = menu_picture();
    if (ap.grid.rows > ALL_PAGES_PER_PICTURE && !ap.lent) {
        ap.lent = slide_lend(&ap.pictures[1], &ap.pictures[2]);
    }
    return ap.pictures[0] != nullptr && (ap.grid.rows <= ALL_PAGES_PER_PICTURE || ap.lent);
}

static bool draw_row(int row)
{
    all_pages_slot_t slot = all_pages_slot(row);
    lv_draw_buf_t   *whole = ap.pictures[slot.picture], part;
    uint32_t         stride = whole->header.stride;
    if (lv_draw_buf_init(&part, LAYOUT_SCREEN_W, ALL_PAGES_PITCH, LV_COLOR_FORMAT_RGB888, stride,
                         whole->data + (size_t)slot.y * stride, stride * ALL_PAGES_PITCH) != LV_RESULT_OK ||
        lv_snapshot_take_to_draw_buf(ap.row[row], LV_COLOR_FORMAT_RGB888, &part) != LV_RESULT_OK) {
        LOG_W("cannot draw row %d", row);
        return false;
    }
    ap.drawn |= 1u << row;
    ap.under = false;
    return true;
}

/* The screen without this one, into the menu's picture. Nothing on screen changes. Only while the tiles do not scroll:
 * the rows need that picture then. */
static void prepare_under(void)
{
    lv_draw_buf_t *picture = menu_picture();
    if (ap.slide == nullptr || picture == nullptr || ap.grid.height > LAYOUT_SCREEN_H ||
        (ap.under && lv_tick_elaps(ap.under_at) < UNDER_AGE_MS)) {
        return;
    }
    lv_display_t *disp = lv_obj_get_display(ap.panel);
    lv_refr_now(disp);   /* what waits to be drawn would be lost */
    lv_display_enable_invalidation(disp, false);
    ap.actions->covering(false);
    lv_obj_set_hidden(ap.panel, true);
    ap.under = lv_snapshot_take_to_draw_buf(lv_screen_active(), LV_COLOR_FORMAT_RGB888, picture) == LV_RESULT_OK;
    ap.under_at = lv_tick_get();
    lv_obj_set_hidden(ap.panel, false);
    ap.actions->covering(true);
    lv_display_enable_invalidation(disp, true);
}

/* One row at a time, so that a touch is not kept waiting. */
static void prepare(void)
{
    if (!have_pictures()) {
        return;
    }
    for (int i = 0; i < ap.grid.rows; i++) {
        if ((ap.drawn & (1u << i)) == 0) {
            (void)draw_row(i);
            return;
        }
    }
}

/* ---- scrolling ---- */

static void scroll_began(lv_event_t *e)
{
    (void)e;
    lv_indev_t *indev = lv_indev_active();
    if (ap.scrolling || ap.motion != AT_REST || !ap.open || indev == nullptr || lv_indev_get_scroll_obj(indev) != ap.panel ||
        !have_pictures()) {
        return;
    }
    for (int i = 0; i < ap.grid.rows; i++) {
        if ((ap.drawn & (1u << i)) == 0 && !draw_row(i)) {
            return;
        }
    }
    if (!ap.slide->begin(ap.slide->ctx)) {
        return;
    }
    lv_display_enable_invalidation(lv_obj_get_display(ap.panel), false);
    ap.scrolling = true;
    ap.shown_y = lv_obj_get_scroll_y(ap.panel);
}

static void scroll_show(void)
{
    int32_t y = lv_obj_get_scroll_y(ap.panel);
    if (y == ap.shown_y) {
        return;
    }
    all_pages_strip_t strip[ALL_PAGES_STRIPS];
    int               n = all_pages_strips(&ap.grid, y, strip);
    hal_band_t        band[ALL_PAGES_STRIPS];
    for (int i = 0; i < n; i++) {
        all_pages_slot_t slot = all_pages_slot(strip[i].row);
        band[i] = (hal_band_t){.pixels = ap.pictures[slot.picture]->data, .from_y = slot.y + strip[i].from_y, .y = strip[i].y,
                               .h = strip[i].h};
    }
    ap.shown_y = y;
    ap.slide->bands(ap.slide->ctx, band, n);
}

static void scroll_finish(void)
{
    if (!ap.scrolling) {
        return;
    }
    ap.scrolling = false;
    ap.slide->wait(ap.slide->ctx);
    lv_display_t *disp = lv_obj_get_display(ap.panel);
    lv_display_enable_invalidation(disp, true);
    lv_obj_invalidate(lv_screen_active());
    lv_obj_invalidate(lv_display_get_layer_top(disp));
    lv_refr_now(disp);
}

/* ---- the tiles ---- */

static void destroy(void)
{
    if (ap.panel != nullptr) {
        lv_obj_delete(ap.panel);
        ap.panel = nullptr;
    }
    for (int i = 0; i < 2; i++) {
        lv_free(ap.ground[i].pixels);
        ap.ground[i].pixels = nullptr;
    }
}

static void draw_ground(ground_t *g, block_look_t look, int h)
{
    g->pixels = lv_malloc((size_t)ALL_PAGES_TILE_W * (size_t)h * 3);
    if (g->pixels == nullptr) {
        return;
    }
    block_picture(look, ALL_PAGES_TILE_W, h, GRID_BLOCK_RADIUS, g->pixels);
    g->image = (lv_image_dsc_t){
        .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB888, .w = ALL_PAGES_TILE_W, .h = (uint32_t)h,
                   .stride = ALL_PAGES_TILE_W * 3},
        .data_size = (uint32_t)(ALL_PAGES_TILE_W * h * 3),
        .data = g->pixels,
    };
}

static void tile_clicked(lv_event_t *e)
{
    const all_pages_tile_t *t = &ap.tile[(int)(intptr_t)lv_event_get_user_data(e)];
    if (t->kind == ALL_PAGES_SETTINGS) {
        all_pages_screen_close_now();
        ap.actions->settings();
    } else if (t->kind != ALL_PAGES_EXAMPLE) {
        ap.under = ap.under && page_of(t) == ap.here;
        lv_display_t *disp = lv_obj_get_display(ap.panel);
        lv_display_enable_invalidation(disp, false);   /* as in uncover() */
        ap.actions->covering(false);
        ap.actions->page(page_of(t));
        lv_display_enable_invalidation(disp, true);
        all_pages_screen_show(false, PAGE_COUNT, ap.dots);
    }
}

/* The finger is on it, not yet lifted: the page gets ready, so the tap does not wait for that. Not where the finger
 * may be starting a scroll instead. */
static void tile_pressed(lv_event_t *e)
{
    const all_pages_tile_t *t = &ap.tile[(int)(intptr_t)lv_event_get_user_data(e)];
    if (t->kind != ALL_PAGES_EXAMPLE && ap.open && ap.motion == AT_REST && ap.grid.height <= LAYOUT_SCREEN_H) {
        ap.actions->aim(t->kind == ALL_PAGES_SETTINGS ? PAGE_COUNT : page_of(t));
    }
}

static void build_tile(lv_obj_t *row, int i)
{
    static const struct {
        const char *name;
        icon_t      icon;
    } PAGES[PAGE_COUNT] = {
        [PAGE_HOME] = {"Home", ICON_HOME},          [PAGE_SYSTEM] = {"System", ICON_PC},
        [PAGE_STOCKS] = {"Stocks", ICON_TREND},     [PAGE_WEATHER] = {"Weather", ICON_CLOUD},
        [PAGE_FLIGHTS] = {"Flights", ICON_PLANE},   [PAGE_PRINTER] = {"Printer", ICON_PRINTER},
        [PAGE_USAGE] = {"AI usage", ICON_AI},
    };
    const all_pages_tile_t *t = &ap.tile[i];
    page_id_t page = page_of(t);
    char      example[16];
    const char *name = "Settings";
    icon_t      icon = ICON_GEAR;
    if (page < PAGE_COUNT) {
        name = PAGES[page].name;
        icon = PAGES[page].icon;
    } else if (t->kind == ALL_PAGES_EXAMPLE) {
        snprintf(example, sizeof example, "Example %d", t->index + 1);
        name = example;
        icon = ICON_PAGES;
    }
    int x, y, h = ap.grid.tile_h;
    all_pages_place(&ap.grid, i, &x, &y);
    bool      here = page < PAGE_COUNT && page == ap.here;
    ground_t *g = &ap.ground[here];
    lv_obj_t *tile;
    if (g->pixels != nullptr) {
        tile = lv_image_create(row);
        lv_image_set_src(tile, &g->image);
    } else {   /* no memory: LVGL shades it itself */
        tile = block_create(row, (layout_rect_t){0, 0, ALL_PAGES_TILE_W, (int16_t)h}, here ? BLOCK_CHOSEN : BLOCK_NORMAL,
                            GRID_BLOCK_RADIUS);
    }
    lv_obj_set_pos(tile, x, ALL_PAGES_GAP);
    lv_obj_set_size(tile, ALL_PAGES_TILE_W, h);
    lv_obj_set_scrollable(tile, false);
    lv_obj_set_clickable(tile, true);
    lv_obj_add_event_cb(tile, tile_pressed, LV_EVENT_PRESSED, (void *)(intptr_t)i);
    lv_obj_add_event_cb(tile, tile_clicked, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    int top = (h - CONTENT_H) / 2;
    lv_obj_set_pos(icon_create(tile, icon, STYLE_ICON_72, STYLE_TEXT), ICON_AT_X, top);
    text_place(text_create(tile, STYLE_TITLE, STYLE_TEXT, name), ALL_PAGES_TILE_W / 2, top + 112, LV_TEXT_ALIGN_CENTER);

    ap.dot[i] = lv_obj_create(tile);
    lv_obj_remove_style_all(ap.dot[i]);
    lv_obj_set_pos(ap.dot[i], ALL_PAGES_TILE_W - 22 - 14, 20);
    lv_obj_set_size(ap.dot[i], 14, 14);
    lv_obj_set_clickable(ap.dot[i], false);
    lv_obj_set_scrollable(ap.dot[i], false);
    lv_obj_set_style_radius(ap.dot[i], 7, 0);
    lv_obj_set_style_bg_color(ap.dot[i], STYLE_WARNING, 0);
    lv_obj_set_style_bg_opa(ap.dot[i], LV_OPA_COVER, 0);
    lv_obj_set_hidden(ap.dot[i], !((page == PAGE_PRINTER && ap.dots.printer) || (page == PAGE_USAGE && ap.dots.usage)));
}

static lv_obj_t *plain(lv_obj_t *parent, int y, int h)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_set_pos(obj, 0, y);
    lv_obj_set_size(obj, LAYOUT_SCREEN_W, h);
    lv_obj_set_style_bg_color(obj, STYLE_BACKGROUND, 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    return obj;
}

static void build(void)
{
    int count = all_pages_tiles(ap.settings, ap.examples, ap.tile);
    ap.grid = all_pages_grid(count);
    draw_ground(&ap.ground[0], BLOCK_NORMAL, ap.grid.tile_h);
    draw_ground(&ap.ground[1], BLOCK_HERE, ap.grid.tile_h);
    ap.panel = plain(ap.parent, 0, LAYOUT_SCREEN_H);
    lv_obj_set_scroll_dir(ap.panel, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(ap.panel, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_scroll_elastic(ap.panel, false);
    lv_obj_set_scrollable(ap.panel, ap.grid.height > LAYOUT_SCREEN_H);
    lv_obj_set_style_pad_bottom(ap.panel, ALL_PAGES_MARGIN, 0);
    lv_obj_add_event_cb(ap.panel, scroll_began, LV_EVENT_SCROLL_BEGIN, nullptr);
    int pitch = ap.grid.tile_h + ALL_PAGES_GAP;
    for (int r = 0; r < ap.grid.rows; r++) {
        ap.row[r] = plain(ap.panel, ALL_PAGES_MARGIN - ALL_PAGES_GAP + r * pitch, pitch);
        lv_obj_set_scrollable(ap.row[r], false);
        lv_obj_set_clickable(ap.row[r], false);
    }
    for (int i = 0; i < ap.grid.count; i++) {
        build_tile(ap.row[i / ALL_PAGES_COLUMNS], i);
    }
    ap.drawn = 0;
}

/* ---- opening and closing ---- */

bool all_pages_screen_shown(void)
{
    return ap.open || ap.motion != AT_REST;
}

bool all_pages_screen_moving(void)
{
    return ap.motion != AT_REST || ap.scrolling;
}

void all_pages_screen_forget(void)
{
    ap.under = false;
}

int all_pages_screen_scrolled(void)
{
    return ap.panel != nullptr ? (int)lv_obj_get_scroll_y(ap.panel) : 0;
}

/* The top of the screen at row `y`: one step of the motion. */
static void place(void *panel, int32_t y)
{
    if (!ap.by_pictures) {
        lv_obj_set_y(panel, y);
        return;
    }
    lv_draw_buf_t *picture = menu_picture();
    hal_part_t     part = {.x = 0, .w = LAYOUT_SCREEN_W, .h = LAYOUT_SCREEN_H};
    if (ap.open) {
        part.pixels = picture->data;
        part.pixels_w = LAYOUT_SCREEN_W;
        part.pixels_h = LAYOUT_SCREEN_H;
    }
    ap.slide->lay(ap.slide->ctx, ap.open ? nullptr : picture->data, &part, y);
}

/* As menu.c does: while it opens, the screen moves over the page, drawn here; while it closes, the screen as it shows moves
 * over the page without it. LVGL draws nothing until finish(). */
static bool take_pictures(lv_display_t *disp)
{
    lv_draw_buf_t *picture = menu_picture();
    if (picture == nullptr) {
        return false;
    }
    /* The move starts from the screen as it was last drawn: that is the page, or this screen. What has changed since is
     * not drawn now, which would hold the first step back; finish() redraws everything. */
    lv_inv_area(disp, nullptr);
    if (!ap.slide->begin(ap.slide->ctx)) {
        return false;
    }
    lv_display_enable_invalidation(disp, false);
    lv_obj_set_hidden(ap.panel, !ap.open);
    bool ok = (!ap.open && ap.under) ||
              lv_snapshot_take_to_draw_buf(ap.open ? ap.panel : lv_screen_active(), LV_COLOR_FORMAT_RGB888, picture) ==
                  LV_RESULT_OK;
    ap.under = false;
    if (!ok) {
        lv_display_enable_invalidation(disp, true);
    }
    return ok;
}

static void start(void)
{
    ap.motion = MOVING;
    ap.drawn = 0;   /* the menu's picture is taken for the motion */
    ap.by_pictures = ap.slide != nullptr && take_pictures(lv_obj_get_display(ap.panel));
    lv_obj_set_hidden(ap.panel, false);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, ap.panel);
    lv_anim_set_exec_cb(&a, place);
    lv_anim_set_values(&a, ap.open ? LAYOUT_SCREEN_H : 0, ap.open ? 0 : LAYOUT_SCREEN_H);
    lv_anim_set_duration(&a, ap.open ? OPEN_MS : CLOSE_MS);
    lv_anim_set_path_cb(&a, ap.open ? lv_anim_path_ease_out : lv_anim_path_ease_in);
    if (!ap.by_pictures) {
        lv_obj_set_y(ap.panel, ap.open ? LAYOUT_SCREEN_H : 0);
    }
    lv_anim_start(&a);
}

/* The motion is over, or cut short. */
static void finish(void)
{
    lv_display_t *disp = lv_obj_get_display(ap.panel);
    lv_anim_delete(ap.panel, place);
    bool by_pictures = ap.motion == MOVING && ap.by_pictures;
    ap.motion = AT_REST;
    if (by_pictures) {
        ap.slide->wait(ap.slide->ctx);
        lv_display_enable_invalidation(disp, true);
    }
    if (ap.open) {
        lv_obj_set_y(ap.panel, 0);
        lv_obj_set_hidden(ap.panel, false);
        ap.actions->covering(true);
    } else {
        destroy();
        give_back();
    }
    if (by_pictures) {
        lv_obj_invalidate(lv_screen_active());
        lv_obj_invalidate(lv_display_get_layer_top(disp));
    }
}

/* The page comes back underneath, without drawing: nothing of it shows yet, and a redraw now would hold the first step
 * back. The motion redraws what it uncovers. */
static void uncover(void)
{
    lv_display_t *disp = lv_obj_get_display(ap.panel);
    lv_display_enable_invalidation(disp, false);
    ap.actions->covering(false);
    lv_display_enable_invalidation(disp, true);
}

void all_pages_screen_show(bool on, page_id_t here, all_pages_dots_t dots)
{
    if (on == ap.open) {
        return;
    }
    scroll_finish();
    if (ap.motion != AT_REST) {
        finish();
    }
    ap.open = on;
    ap.motion = ASKED;
    ap.dots = dots;
    if (on) {
        ap.under = false;
        ap.here = here;
        build();
        lv_obj_set_hidden(ap.panel, true);
        lv_obj_move_foreground(ap.panel);
    } else {
        uncover();
    }
}

void all_pages_screen_close_now(void)
{
    if (!all_pages_screen_shown()) {
        return;
    }
    scroll_finish();
    if (ap.open) {
        all_pages_screen_show(false, PAGE_COUNT, ap.dots);
    }
    if (ap.motion != AT_REST) {
        finish();
    }
}

void all_pages_screen_frame(void)
{
    if (ap.motion == ASKED) {
        start();
    } else if (ap.motion == MOVING) {
        if (lv_anim_get(ap.panel, place) == nullptr) {
            lv_display_t *disp = lv_obj_get_display(ap.panel);
            bool          drawn = ap.by_pictures;
            finish();
            if (drawn) {
                lv_refr_now(disp);   /* now: a swipe that begins before it would keep the old screen */
            }
        }
    } else if (ap.scrolling) {
        scroll_show();
        if (!lv_obj_is_scrolling(ap.panel) && lv_anim_get(ap.panel, nullptr) == nullptr) {
            scroll_finish();
        }
    } else if (ap.open) {
        uint32_t idle = lv_display_get_inactive_time(lv_obj_get_display(ap.panel));
        if (idle >= UNDER_QUIET_MS) {
            if (ap.grid.height > LAYOUT_SCREEN_H) {
                prepare();   /* the rows, ready for a scroll */
            } else {
                prepare_under();   /* the page, ready for closing */
            }
        }
    }
}

void all_pages_screen_set_dots(all_pages_dots_t dots)
{
    if (!ap.open || ap.scrolling || (dots.printer == ap.dots.printer && dots.usage == ap.dots.usage)) {
        return;
    }
    ap.dots = dots;
    for (int i = 0; i < ap.grid.count; i++) {
        page_id_t page = page_of(&ap.tile[i]);
        if (page == PAGE_PRINTER || page == PAGE_USAGE) {
            lv_obj_set_hidden(ap.dot[i], !(page == PAGE_PRINTER ? dots.printer : dots.usage));
            ap.drawn &= ~(1u << (i / ALL_PAGES_COLUMNS));
        }
    }
}

void all_pages_screen_rebuild(void)
{
    if (!ap.open) {
        return;
    }
    scroll_finish();
    if (ap.motion != AT_REST) {
        finish();
    }
    destroy();
    build();
    ap.under = false;
    lv_obj_move_foreground(ap.panel);
}

void all_pages_screen_set_examples(int count)
{
    ap.examples = count < 0 ? 0 : count;
    all_pages_screen_rebuild();
}

/* ---- the finger ---- */

/* Every press, whatever it lands on, before LVGL scrolls anything with it. */
static void pressed(lv_event_t *e)
{
    (void)e;
    lv_indev_get_point(ap.indev, &ap.from);
    ap.may_open = !ap.open && ap.motion == AT_REST && ap.from.y >= LAYOUT_SCREEN_H - EDGE && ap.actions->allowed();
    ap.may_close = ap.open && ap.motion == AT_REST && !ap.scrolling && lv_obj_get_scroll_y(ap.panel) <= 0;
    /* From the edge nothing may scroll before it is clear whether this opens the screen. */
    lv_indev_set_scroll_limit(ap.indev, ap.may_open ? PULL + PULL / 2 : LV_INDEV_DEF_SCROLL_LIMIT);
}

static void released(lv_event_t *e)
{
    (void)e;
    lv_indev_set_scroll_limit(ap.indev, LV_INDEV_DEF_SCROLL_LIMIT);
    ap.may_open = ap.may_close = false;
}

void all_pages_screen_finger(void)
{
    if ((!ap.may_open && !ap.may_close) || lv_indev_get_state(ap.indev) != LV_INDEV_STATE_PRESSED) {
        return;
    }
    lv_point_t p;
    lv_indev_get_point(ap.indev, &p);
    int down = p.y - ap.from.y, aside = LV_ABS(p.x - ap.from.x);
    if (ap.may_open) {
        if (aside >= SIDEWAYS && aside > -down) {
            ap.may_open = false;
            lv_indev_set_scroll_limit(ap.indev, LV_INDEV_DEF_SCROLL_LIMIT);
        } else if (-down >= PULL && aside < -down) {
            ap.may_open = false;
            lv_indev_set_scroll_limit(ap.indev, LV_INDEV_DEF_SCROLL_LIMIT);
            lv_indev_wait_release(ap.indev);   /* the finger is still down: no tap on what lies there */
            ap.actions->open();
        }
    } else if (down < -SIDEWAYS) {
        ap.may_close = false;   /* it went up first: this finger scrolls */
    } else if (down >= PULL && aside < down && ap.open) {
        ap.may_close = false;
        lv_indev_wait_release(ap.indev);
        all_pages_screen_show(false, PAGE_COUNT, ap.dots);
    }
}

/* The first pointer: the touch screen, or the mouse of the simulator. */
static void watch_finger(void)
{
    for (lv_indev_t *i = lv_indev_get_next(nullptr); i != nullptr; i = lv_indev_get_next(i)) {
        if (lv_indev_get_type(i) == LV_INDEV_TYPE_POINTER) {
            ap.indev = i;
            lv_indev_add_event_cb(i, pressed, LV_EVENT_PRESSED, nullptr);
            lv_indev_add_event_cb(i, released, LV_EVENT_RELEASED, nullptr);
            return;
        }
    }
    LOG_W("no touch: the all-pages screen cannot be swiped up");
}

void all_pages_screen_create(lv_obj_t *parent, settings_t *settings, const all_pages_actions_t *actions)
{
    ap.parent = parent;
    ap.settings = settings;
    ap.actions = actions;
    ap.here = PAGE_COUNT;
    watch_finger();
}

void all_pages_screen_set_slide(const hal_slide_t *slide)
{
    ap.slide = slide;
}
