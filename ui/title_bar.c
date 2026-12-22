#include "title_bar.h"

#include "layout.h"
#include "state_view.h"
#include "text.h"

constexpr int BASELINE = 37;
constexpr int ICON_X = 24;
constexpr int NAME_X = 56;
constexpr int NAME_W = 400;     /* a long city name is cut before it reaches the note */
constexpr int CLOCK_X = 1256;
constexpr int ALERT_PAD = 24;   /* left and right of a warning: the whole width is the target */
constexpr int ALERT_GAP = 10;
constexpr int MIDDLE = 29;      /* of the arrow and the note, near the middle of the letters */
#ifdef DASH_DEV_BUILD
constexpr int DEV_X = 1130;
#endif

static struct {
    lv_obj_t *bar, *back, *name, *clock, *note, *old, *alert, *alert_icon, *alert_text;
#ifdef DASH_DEV_BUILD
    lv_obj_t *dev;
#endif
    void (*on_back)(void);
    void (*on_alert)(void);
    bool cleared, has_note, warn, has_alert;
} tb;

static lv_obj_t *box(lv_obj_t *parent, int x, int w)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_set_scrollable(obj, false);
    lv_obj_set_pos(obj, x, 0);
    lv_obj_set_size(obj, w, GRID_TITLE_H);
    return obj;
}

static void update(void)
{
    lv_obj_set_hidden(tb.back, tb.cleared);
    lv_obj_set_hidden(tb.clock, tb.cleared);
    lv_obj_set_hidden(tb.note, tb.cleared || !tb.has_note || tb.warn);
    lv_obj_set_hidden(tb.old, tb.cleared || !tb.has_note || !tb.warn);
    lv_obj_set_hidden(tb.alert, tb.cleared || tb.has_note || !tb.has_alert);
#ifdef DASH_DEV_BUILD
    lv_obj_set_hidden(tb.dev, tb.cleared);
#endif
}

static void back_clicked(lv_event_t *e)
{
    (void)e;
    tb.on_back();
}

static void alert_clicked(lv_event_t *e)
{
    (void)e;
    if (tb.on_alert != nullptr) {
        tb.on_alert();
    }
}

static void create_alert(void)
{
    tb.alert = box(tb.bar, 0, LV_SIZE_CONTENT);
    lv_obj_set_align(tb.alert, LV_ALIGN_TOP_MID);
    lv_obj_set_style_pad_hor(tb.alert, ALERT_PAD, 0);
    lv_obj_set_clickable(tb.alert, true);
    lv_obj_set_event_bubble(tb.alert, true);   /* it lies where the menu is pulled down: the bar sees the finger too */
    lv_obj_add_event_cb(tb.alert, alert_clicked, LV_EVENT_CLICKED, nullptr);
    tb.alert_icon = icon_create(tb.alert, ICON_WARN, STYLE_ICON_24, STYLE_WARNING);
    lv_obj_set_pos(tb.alert_icon, 0, MIDDLE - STYLE_ICON_24 / 2);
    tb.alert_text = text_create(tb.alert, STYLE_BODY, STYLE_WARNING, "");
    text_place(tb.alert_text, STYLE_ICON_24 + ALERT_GAP, BASELINE, LV_TEXT_ALIGN_LEFT);
}

lv_obj_t *title_bar_create(lv_obj_t *parent, void (*on_back)(void))
{
    tb.on_back = on_back;
    tb.bar = box(parent, 0, LAYOUT_SCREEN_W);
    tb.back = box(tb.bar, 0, LV_SIZE_CONTENT);   /* arrow and name are one target */
    lv_obj_set_style_pad_right(tb.back, ICON_X, 0);
    lv_obj_set_clickable(tb.back, true);
    lv_obj_add_event_cb(tb.back, back_clicked, LV_EVENT_CLICKED, nullptr);
    lv_obj_set_pos(icon_create(tb.back, ICON_BACK, STYLE_ICON_24, STYLE_TEXT), ICON_X, MIDDLE - STYLE_ICON_24 / 2);
    tb.name = text_create(tb.back, STYLE_BODY, STYLE_TEXT, "");
    text_place(tb.name, NAME_X, BASELINE, LV_TEXT_ALIGN_LEFT);
    text_limit(tb.name, NAME_W);
    tb.clock = text_create(tb.bar, STYLE_BODY, STYLE_TEXT, "--:--");
    text_place(tb.clock, CLOCK_X, BASELINE, LV_TEXT_ALIGN_RIGHT);
    tb.note = text_create(tb.bar, STYLE_BODY, STYLE_QUIET, "");
    text_place(tb.note, LAYOUT_SCREEN_W / 2, BASELINE, LV_TEXT_ALIGN_CENTER);
    tb.old = state_view_old(tb.bar, "");
    lv_obj_align(tb.old, LV_ALIGN_TOP_MID, 0, MIDDLE - lv_font_get_line_height(STYLE_BODY.font) / 2);
    create_alert();
#ifdef DASH_DEV_BUILD
    tb.dev = text_create(tb.bar, STYLE_LABEL, STYLE_QUIET, "");
    text_place(tb.dev, DEV_X, BASELINE, LV_TEXT_ALIGN_RIGHT);
#endif
    update();
    return tb.bar;
}

void title_bar_show(bool on)
{
    if (lv_obj_is_hidden(tb.bar) == on) {
        lv_obj_set_hidden(tb.bar, !on);
    }
}

void title_bar_set_name(const char *name)
{
    text_set(tb.name, name);
}

void title_bar_set_clock(const char *time)
{
    text_set(tb.clock, time);
}

void title_bar_set_note(const char *text, bool warn)
{
    tb.has_note = text[0] != '\0';
    tb.warn = warn;
    if (tb.has_note && warn) {
        state_view_old_set(tb.old, text);
    } else if (tb.has_note) {
        text_set(tb.note, text);
    }
    update();
}

void title_bar_set_alert(const char *text, bool notice, void (*on_tap)(void))
{
    tb.has_alert = text[0] != '\0';
    tb.on_alert = on_tap;
    if (tb.has_alert) {
        text_set(tb.alert_text, text);
        text_set_color(tb.alert_text, notice ? STYLE_QUIET : STYLE_WARNING);
        icon_set_color(tb.alert_icon, notice ? STYLE_QUIET : STYLE_WARNING);
    }
    update();
}

void title_bar_clear(bool on)
{
    tb.cleared = on;
    update();
}

#ifdef DASH_DEV_BUILD
void title_bar_set_dev(const char *text)
{
    text_set(tb.dev, text);
}
#endif
