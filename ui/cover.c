#include "cover.h"

#include "layout.h"
#include "text.h"

constexpr int CLOCK_BASELINE = 291;
constexpr int DATE_BASELINE = 385;

static struct {
    lv_obj_t    *cover, *clock, *date;
    cover_kind_t kind;
    void       (*on_touch)(cover_kind_t was);
} cv;

static void touched(lv_event_t *e)
{
    (void)e;
    cover_kind_t was = cv.kind;
    lv_indev_wait_release(lv_indev_active());   /* the rest of this touch does nothing */
    cover_show(COVER_NONE);
    cv.on_touch(was);
}

void cover_create(lv_obj_t *parent, void (*on_touch)(cover_kind_t was))
{
    cv.on_touch = on_touch;
    cv.cover = lv_obj_create(parent);
    lv_obj_remove_style_all(cv.cover);
    lv_obj_set_scrollable(cv.cover, false);
    lv_obj_set_size(cv.cover, LAYOUT_SCREEN_W, LAYOUT_SCREEN_H);
    lv_obj_set_style_bg_color(cv.cover, STYLE_BEDSIDE_BACK, 0);
    lv_obj_set_style_bg_opa(cv.cover, LV_OPA_COVER, 0);
    lv_obj_add_event_cb(cv.cover, touched, LV_EVENT_PRESSED, nullptr);
    cv.clock = text_create(cv.cover, STYLE_BEDSIDE, STYLE_BEDSIDE_CLOCK, "--:--");
    text_place(cv.clock, LAYOUT_SCREEN_W / 2, CLOCK_BASELINE, LV_TEXT_ALIGN_CENTER);
    cv.date = text_create(cv.cover, STYLE_TITLE, STYLE_BEDSIDE_DATE, "");
    text_place(cv.date, LAYOUT_SCREEN_W / 2, DATE_BASELINE, LV_TEXT_ALIGN_CENTER);
    lv_obj_set_hidden(cv.cover, true);
}

void cover_show(cover_kind_t kind)
{
    cv.kind = kind;
    lv_obj_set_hidden(cv.clock, kind != COVER_BEDSIDE);
    lv_obj_set_hidden(cv.date, kind != COVER_BEDSIDE);
    lv_obj_set_hidden(cv.cover, kind == COVER_NONE);
}

cover_kind_t cover_shown(void)
{
    return cv.kind;
}

void cover_set_time(const char *time, const char *date)
{
    text_set(cv.clock, time);
    text_set(cv.date, date);
}
