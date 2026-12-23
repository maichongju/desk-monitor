#define LOG_TAG "slide"

#include "slide.h"

#include "base/logger.h"
#include "block.h"
#include "layout.h"
#include "shell.h"
#include "lvgl_private.h"   /* lv_inv_area(): to drop areas not drawn yet */

/* A picture of a page is not made again sooner than this, and only while the screen is not being touched. */
constexpr uint32_t REMAKE_MS = 3000;
constexpr uint32_t QUIET_MS = 200;
constexpr int SIDES = 2;

typedef struct {
    lv_draw_buf_t *buf;
    int            page;      /* -1: nothing in it */
    uint32_t       stamp;     /* of the records the page shows, when it was made */
    uint32_t       made_at;
    bool           stale;     /* make it again at the next quiet moment */
} picture_t;

static struct {
    const hal_slide_t *hal;
    lv_obj_t          *tv;
    lv_obj_t *const   *tiles;
    const store_t     *store;
    picture_t          pics[SIDES];
    int                page;        /* on screen, as slide_frame() last heard */
    bool               off;
    bool               lent;        /* the pictures hold something else: none are made */
    /* while pages move */
    bool               active;
    int32_t            shown_x;     /* the scroll position of the step last asked for */
    int                from;        /* the page of the kept screen */
} sl;

/* ---- the pictures ---- */

/* The page whose tile starts at `x`, or -1. */
static int page_at(int32_t x)
{
    for (int i = 0; i < PAGE_COUNT; i++) {
        if (lv_obj_get_x(sl.tiles[i]) == x) {
            return i;
        }
    }
    return -1;
}

/* The page beside `page` on `side` (-1 left, 1 right), or -1. */
static int neighbour(int page, int side)
{
    return page_at(lv_obj_get_x(sl.tiles[page]) + side * LAYOUT_SCREEN_W);
}

/* A number that changes when something the page shows does. */
static uint32_t stamp_of(int page)
{
    static const uint8_t SHOWN[PAGE_COUNT][8] = {
        /* each list is ended by STORE_COUNT */
        [PAGE_HOME] = {STORE_TIME, STORE_WEATHER, STORE_STOCKS, STORE_SYS, STORE_PRINTER, STORE_FLIGHTS, STORE_USAGE, STORE_COUNT},
        [PAGE_SYSTEM] = {STORE_SYS, STORE_COUNT},
        [PAGE_STOCKS] = {STORE_STOCKS, STORE_COUNT},
        [PAGE_WEATHER] = {STORE_WEATHER, STORE_COUNT},
        [PAGE_FLIGHTS] = {STORE_FLIGHTS, STORE_COUNT},
        [PAGE_PRINTER] = {STORE_PRINTER, STORE_COUNT},
        [PAGE_USAGE] = {STORE_TIME, STORE_USAGE, STORE_COUNT},   /* the time left counts down */
    };
    uint32_t stamp = 0, now = lv_tick_get();
    for (int i = 0; SHOWN[page][i] != STORE_COUNT; i++) {
        store_info_t info;
        if (store_info(sl.store, (store_id_t)SHOWN[page][i], now, &info)) {
            stamp = stamp * 31u + info.version;
        }
    }
    return stamp;
}

static picture_t *picture_of(int page)
{
    for (int i = 0; i < SIDES; i++) {
        if (sl.pics[i].page == page) {
            return &sl.pics[i];
        }
    }
    return nullptr;
}

static bool make(picture_t *pic, int page)
{
    uint32_t start = lv_tick_get(), stamp = stamp_of(page);
    if (lv_snapshot_take_to_draw_buf(sl.tiles[page], LV_COLOR_FORMAT_RGB888, pic->buf) != LV_RESULT_OK) {
        pic->page = -1;
        LOG_W("cannot draw the picture of %s", page_name((page_id_t)page));
        return false;
    }
    pic->page = page;
    pic->stamp = stamp;
    pic->made_at = lv_tick_get();
    pic->stale = false;
    LOG_D("picture of %s drawn in %u ms", page_name((page_id_t)page), (unsigned)(pic->made_at - start));
    return true;
}

/* One long piece of work a call, so that a touch is not kept waiting for two: a page without a background gets that
 * first, its picture at the next call. */
static void make_ahead(picture_t *pic, int page)
{
    if (!block_page_ready(sl.tiles[page])) {
        make(pic, page);
    }
}

/* Makes at most one picture: the pages beside the one on screen. */
static void prepare(void)
{
    int want[SIDES] = {neighbour(sl.page, -1), neighbour(sl.page, 1)};
    for (int s = 0; s < SIDES; s++) {
        if (want[s] < 0) {
            continue;
        }
        picture_t *pic = picture_of(want[s]);
        if (pic == nullptr) {   /* take the one that holds neither neighbour */
            pic = &sl.pics[0];
            if (pic->page >= 0 && pic->page == want[1 - s]) {
                pic = &sl.pics[1];
            }
            make_ahead(pic, want[s]);
            return;
        }
        if (pic->stale || (lv_tick_elaps(pic->made_at) >= REMAKE_MS && pic->stamp != stamp_of(want[s]))) {
            make_ahead(pic, want[s]);
            return;
        }
    }
}

void slide_forget(void)
{
    for (int i = 0; i < SIDES; i++) {
        sl.pics[i].stale = true;
    }
}

void slide_drop(void)
{
    for (int i = 0; i < SIDES; i++) {
        sl.pics[i].page = -1;
    }
}

/* ---- while the pages move ---- */

static void scroll_began(lv_event_t *e)
{
    (void)e;
    lv_indev_t *indev = lv_indev_active();
    if (sl.off || sl.active || indev == nullptr || lv_indev_get_scroll_obj(indev) != sl.tv) {
        return;   /* only a finger starts a slide; a jump to a page is drawn as usual */
    }
    int32_t x = lv_obj_get_scroll_x(sl.tv);
    int     from = page_at(x);
    if (from < 0 || !sl.hal->begin(sl.hal->ctx)) {
        return;
    }
    /* The slide starts from the screen as it was last drawn. What has changed since is not drawn now: that would hold
     * the first step back, and finish() redraws everything anyway. */
    lv_display_t *disp = lv_obj_get_display(sl.tv);
    lv_inv_area(disp, nullptr);
    lv_display_enable_invalidation(disp, false);
    sl.active = true;
    sl.shown_x = x;
    sl.from = from;
}

/* The pixels for `page` while `other` is beside it: nullptr stands for the kept screen. False when there is no picture. */
static bool pixels_of(int page, int other, const void **out)
{
    *out = nullptr;
    if (page == sl.from) {
        return true;
    }
    picture_t *pic = picture_of(page);
    if (pic == nullptr) {   /* not made ahead: a swipe right after another */
        pic = &sl.pics[0];
        if (pic->page >= 0 && pic->page == other) {
            pic = &sl.pics[1];
        }
        sl.hal->wait(sl.hal->ctx);   /* the step on its way may still read it */
        if (!make(pic, page)) {
            return false;
        }
    }
    *out = pic->buf->data;
    return true;
}

/* Shows what the tile view has scrolled to: the two pages either side of that place, however far from the kept screen
 * (a second swipe before the first one has settled goes a page further). */
static void move(void)
{
    int32_t x = lv_obj_get_scroll_x(sl.tv);
    if (x == sl.shown_x) {
        return;
    }
    int32_t offset = (x % LAYOUT_SCREEN_W + LAYOUT_SCREEN_W) % LAYOUT_SCREEN_W;
    int     left = page_at(x - offset), right = offset != 0 ? page_at(x - offset + LAYOUT_SCREEN_W) : -1;
    const void *a = nullptr, *b = nullptr;
    if (left < 0 || (offset != 0 && right < 0) || !pixels_of(left, right, &a) ||
        (offset != 0 && !pixels_of(right, left, &b))) {
        return;   /* past the last page, or no picture: the step before stays */
    }
    /* The title bar stays still while every page in sight has one, as the kept screen then does too. */
    int top = shell_bar_on(sl.from) && shell_bar_on(left) && (right < 0 || shell_bar_on(right)) ? GRID_TITLE_H : 0;
    sl.shown_x = x;
    sl.hal->show(sl.hal->ctx, a, b, (int)offset, top);
}

static void finish(void)
{
    sl.hal->wait(sl.hal->ctx);
    lv_display_t *disp = lv_obj_get_display(sl.tv);
    lv_display_enable_invalidation(disp, true);
    lv_obj_invalidate(lv_screen_active());
    lv_obj_invalidate(lv_display_get_layer_top(disp));
    sl.active = false;
    /* Now, not at the next refresh: a swipe that begins before it would keep the screen from before this slide. */
    lv_refr_now(disp);
}

/* Ends the slide once the tile view has come to rest, whether or not a finger is still down (a menu being pulled must
 * show). Left between two pages with nothing that will move it on, it is put on the nearer one. */
static void settle(void)
{
    if (lv_obj_is_scrolling(sl.tv) || lv_anim_get(sl.tv, nullptr) != nullptr) {
        return;
    }
    int32_t x = lv_obj_get_scroll_x(sl.tv);
    if (x % LAYOUT_SCREEN_W == 0) {
        finish();
        return;
    }
    lv_indev_t *indev = lv_indev_get_next(nullptr);
    if (indev == nullptr || lv_indev_get_state(indev) != LV_INDEV_STATE_PRESSED) {
        int32_t near = (x + LAYOUT_SCREEN_W / 2) / LAYOUT_SCREEN_W * LAYOUT_SCREEN_W;
        lv_obj_scroll_to_x(sl.tv, page_at(near) >= 0 ? near : lv_obj_get_x(sl.tiles[sl.page]), LV_ANIM_OFF);
    }
}

void slide_frame(int page, bool idle_ok)
{
    if (sl.hal == nullptr) {
        return;
    }
    sl.page = page;
    if (sl.active) {
        move();
        settle();
        return;
    }
    if (!sl.off && !sl.lent && idle_ok && lv_display_get_inactive_time(lv_obj_get_display(sl.tv)) >= QUIET_MS) {
        prepare();
    }
}

bool slide_lend(lv_draw_buf_t **a, lv_draw_buf_t **b)
{
    if (sl.hal == nullptr || sl.active) {
        return false;
    }
    sl.lent = true;
    for (int i = 0; i < SIDES; i++) {
        sl.pics[i].page = -1;
    }
    *a = sl.pics[0].buf;
    *b = sl.pics[1].buf;
    return true;
}

void slide_return(void)
{
    sl.lent = false;
}

int slide_end_now(void)
{
    if (!sl.active) {
        return -1;
    }
    int32_t x = lv_obj_get_scroll_x(sl.tv);
    int     page = page_at((x + LAYOUT_SCREEN_W / 2) / LAYOUT_SCREEN_W * LAYOUT_SCREEN_W);
    page = page >= 0 ? page : sl.page;
    lv_obj_scroll_to_x(sl.tv, lv_obj_get_x(sl.tiles[page]), LV_ANIM_OFF);
    finish();
    return page;
}

bool slide_active(void)
{
    return sl.active;
}

void slide_enable(bool on)
{
    sl.off = !on;
}

void slide_init(const hal_slide_t *slide, lv_obj_t *tv, lv_obj_t *const *tiles, const store_t *store)
{
    sl.tv = tv;
    sl.tiles = tiles;
    sl.store = store;
    for (int i = 0; i < SIDES; i++) {
        sl.pics[i] = (picture_t){.page = -1,
                                 .buf = lv_draw_buf_create(LAYOUT_SCREEN_W, LAYOUT_SCREEN_H, LV_COLOR_FORMAT_RGB888, 0)};
        if (sl.pics[i].buf == nullptr) {
            LOG_W("no memory for the page pictures; pages are drawn while they move");
            return;
        }
    }
    sl.hal = slide;
    lv_obj_add_event_cb(tv, scroll_began, LV_EVENT_SCROLL_BEGIN, nullptr);
}
