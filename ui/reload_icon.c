#define LOG_TAG "reload"

#include "reload_icon.h"

#include "base/logger.h"
#include "shell.h"
#include "style.h"
#include "text.h"

static reload_host_t host;

void reload_icon_create(reload_icon_t *r, lv_obj_t *parent, layout_rect_t block, int right, int top, lv_event_cb_t cb, void *user)
{
    r->icon = icon_create(parent, ICON_RELOAD, STYLE_ICON_24, STYLE_TRACK);
    lv_obj_set_pos(r->icon, block.x + block.w - right - RELOAD_ICON_W, block.y + top);
    r->touch = lv_obj_create(parent);
    lv_obj_remove_style_all(r->touch);
    lv_obj_set_scrollable(r->touch, false);
    lv_obj_set_clickable(r->touch, false);
    lv_obj_set_size(r->touch, RELOAD_ICON_TOUCH_W, RELOAD_ICON_TOUCH_H);
    lv_obj_set_pos(r->touch, block.x + block.w - RELOAD_ICON_TOUCH_W, block.y);
    lv_obj_add_event_cb(r->touch, cb, LV_EVENT_CLICKED, user);
}

void reload_icon_set(const reload_icon_t *r, bool ready, lv_color_t dim)
{
    icon_set_color(r->icon, ready ? STYLE_TEXT : dim);
    lv_obj_set_clickable(r->touch, ready);
}

void reload_icon_host(const reload_host_t *h)
{
    host = *h;
}

static void show(const page_reload_t *p)
{
    reload_icon_set(&p->view, !p->state.running && !shell_wifi_lost(), p->dim);
}

static void clicked(lv_event_t *e)
{
    page_reload_t *p = lv_event_get_user_data(e);
    if (reload_tap(&p->state, lv_tick_get()) && (host.ask == nullptr || !host.ask(p->feed, host.user))) {
        reload_refused(&p->state);
    }
    show(p);
}

void page_reload_create(page_reload_t *p, pages_feed_t feed, lv_obj_t *parent, layout_rect_t block, int right, int top,
                        lv_color_t dim)
{
    p->feed = feed;
    p->dim = dim;
    reload_icon_create(&p->view, parent, block, right, top, clicked, p);
    page_reload_step(p);
}

void page_reload_step(page_reload_t *p)
{
    if (p->view.icon == nullptr) {
        return;
    }
    if (p->state.running) {
        bool done = p->state.fetching && host.busy != nullptr && !host.busy(p->feed, host.user);
        if (!reload_step(&p->state, done, lv_tick_get()) && p->state.fetching) {
            LOG_I("%s: the refresh ended after %u ms%s", p->feed == PAGES_FEED_WEATHER ? "weather" : "stocks",
                  (unsigned)(lv_tick_get() - p->state.since), done ? "" : ", nothing came");
        }
    }
    show(p);
}
