#include "usage_page.h"

#include <stdio.h>
#include <string.h>

#include "block.h"
#include "controls.h"
#include "pages.h"
#include "records.h"
#include "shell.h"
#include "state_view.h"
#include "system/usage.h"
#include "text.h"

/* In a block, from its top left corner. */
constexpr int PAD = 24;
constexpr int BAR_H = 14;
constexpr int SIGN_GAP = 5;
constexpr int DOT = 14;                       /* the status, beside the name */
constexpr int DOT_GAP = 18;
constexpr int DOT_UP = 18;                    /* its top above the name's baseline */
constexpr int RELOAD_UP = 22;                 /* the same of the refresh icon */
constexpr int AGE_UP = 3;                     /* the age words' baseline above the name's */
constexpr int AGE_GAP = 14;                   /* between the age and the icon */
constexpr int TOUCH_W = 96;                   /* the refresh icon's touch area, in the block's corner */
constexpr int TOUCH_H = 72;
constexpr uint32_t WAIT_MS = 30'000;          /* "Updating" at most this long */

/* The heights in a block, which is higher without the title bar (layout.h). */
typedef struct {
    int16_t name;
    int16_t session, session_label, session_reset, session_bar;   /* `session`: the baseline of the large number */
    int16_t week, week_label, week_reset, week_bar;
    int16_t note;
} heights_t;

static const heights_t HEIGHTS[2] = {
    [true] = {45, 130, 92, 126, 150, 260, 226, 260, 282, 344},
    [false] = {49, 142, 104, 138, 162, 290, 256, 290, 312, 382},
};

typedef struct {
    lv_obj_t *number, *sign, *reset, *bar;
} limit_t;

typedef struct {
    limit_t   session, week;
    lv_obj_t *note;
    lv_obj_t *dot, *age, *reload, *touch;
    int       x;                       /* of the number */
} half_t;

/* A refresh that was asked for, and what was there then. It outlives a rebuild of the page. */
typedef struct {
    bool     on;
    uint32_t since;                    /* lv_tick_get() */
    uint8_t  answers;
    int64_t  read_at;
} wait_t;

static struct {
    settings_t *settings;
    lv_obj_t   *page;
    half_t      half[USAGE_SERVICES];  /* by service; unused when it has no numbers */
    unsigned    shown;                 /* bit n: service n has a block */
    bool        built;
    bool        bar;                   /* the title bar stands over it */
    usage_rec_t rec;
    time_rec_t  time;
    uint16_t    version;
    bool        have;
    wait_t      wait[USAGE_SERVICES];
    void      (*ask)(unsigned services, void *user);
    void       *ask_user;
} up;

static lv_obj_t *words(int x, int baseline, lv_text_align_t align, style_text_t style, lv_color_t color, const char *text)
{
    lv_obj_t *label = text_at(up.page, x, baseline, align, style, color);
    text_set(label, text);
    return label;
}

static lv_obj_t *bar_at(int x, int y, int w)
{
    lv_obj_t *bar = controls_bar(up.page, w, 0, STYLE_USAGE);
    controls_bar_set_height(bar, BAR_H);
    lv_obj_set_pos(bar, x, y);
    return bar;
}

static void clicked(lv_event_t *e)
{
    usage_page_tap((usage_id_t)(uintptr_t)lv_event_get_user_data(e));
}

static void build_half(half_t *h, usage_id_t id, layout_rect_t at)
{
    const heights_t *y = &HEIGHTS[up.bar];
    int left = at.x + PAD, right = at.x + at.w - PAD;
    h->x = left;
    words(left, at.y + y->name, LV_TEXT_ALIGN_LEFT, STYLE_TITLE, STYLE_TEXT, usage_name(id));
    h->dot = controls_dot(up.page, DOT);
    lv_obj_set_pos(h->dot, left + text_width(STYLE_TITLE, usage_name(id)) + DOT_GAP, at.y + y->name - DOT_UP);
    h->age = words(right - 24 - AGE_GAP, at.y + y->name - AGE_UP, LV_TEXT_ALIGN_RIGHT, STYLE_LABEL, STYLE_QUIET, "");
    h->reload = icon_create(up.page, ICON_RELOAD, STYLE_ICON_24, STYLE_TRACK);
    lv_obj_set_pos(h->reload, right - 24, at.y + y->name - RELOAD_UP);
    h->touch = lv_obj_create(up.page);
    lv_obj_remove_style_all(h->touch);
    lv_obj_set_scrollable(h->touch, false);
    lv_obj_set_clickable(h->touch, false);
    lv_obj_set_size(h->touch, TOUCH_W, TOUCH_H);
    lv_obj_set_pos(h->touch, at.x + at.w - TOUCH_W, at.y);
    lv_obj_add_event_cb(h->touch, clicked, LV_EVENT_CLICKED, (void *)(uintptr_t)id);
    bool codex = id == USAGE_CODEX;
    h->session.number = words(left, at.y + y->session, LV_TEXT_ALIGN_LEFT, STYLE_VALUE, STYLE_TEXT, "");
    h->session.sign = words(left, at.y + y->session, LV_TEXT_ALIGN_LEFT, STYLE_TITLE, STYLE_TEXT, "%");
    words(right, at.y + y->session_label, LV_TEXT_ALIGN_RIGHT, STYLE_LABEL, STYLE_QUIET, codex ? "Codex 5-hour limit" : "5-hour limit");
    h->session.reset = words(right, at.y + y->session_reset, LV_TEXT_ALIGN_RIGHT, STYLE_BODY, STYLE_TEXT, "");
    h->session.bar = bar_at(left, at.y + y->session_bar, at.w - 2 * PAD);
    h->week.number = words(left, at.y + y->week, LV_TEXT_ALIGN_LEFT, STYLE_LARGE, STYLE_TEXT, "");
    h->week.sign = nullptr;
    words(right, at.y + y->week_label, LV_TEXT_ALIGN_RIGHT, STYLE_LABEL, STYLE_QUIET, codex ? "Codex weekly limit" : "Weekly limit");
    h->week.reset = words(right, at.y + y->week_reset, LV_TEXT_ALIGN_RIGHT, STYLE_BODY, STYLE_TEXT, "");
    h->week.bar = bar_at(left, at.y + y->week_bar, at.w - 2 * PAD);
    h->note = words(left, at.y + y->note, LV_TEXT_ALIGN_LEFT, STYLE_BODY, STYLE_WARNING, "");
}

static void build(void)
{
    lv_obj_clean(up.page);
    const layout_rect_t page = layout_grid(up.bar)->page;
    block_t blocks[USAGE_SERVICES];
    int     n = 0, shown = up.shown == 3 ? 2 : up.shown != 0 ? 1 : 0;
    if (shown == 0) {
        blocks[0] = (block_t){.at = page, .look = BLOCK_NORMAL, .radius = GRID_BLOCK_RADIUS};
        state_view_message(up.page, &(state_view_message_t){
                                        .at = page,
                                        .sentence = "No usage yet",
                                        .hint = "Run the PC app on a computer where Claude Code or Codex is signed in.",
                                        .icon = ICON_AI});
        block_page_set(up.page, blocks, 1);
        return;
    }
    for (int i = 0; i < USAGE_SERVICES; i++) {
        if ((up.shown & (1u << i)) == 0) {
            continue;
        }
        layout_rect_t at = page;
        if (shown == 2) {
            at.w = (int16_t)((page.w - GRID_GAP) / 2);
            at.x = (int16_t)(at.x + n * (at.w + GRID_GAP));
        }
        blocks[n++] = (block_t){.at = at, .look = BLOCK_NORMAL, .radius = GRID_BLOCK_RADIUS};
        build_half(&up.half[i], (usage_id_t)i, at);
    }
    block_page_set(up.page, blocks, (size_t)n);
}

static void refresh_limit(const limit_t *l, const usage_window_t *w, bool week, int64_t now, int offset, bool run_out)
{
    int  pct = usage_pct(w, now);
    bool warn = pct >= USAGE_WARN_PCT;
    char text[48];
    snprintf(text, sizeof text, pct < 0 ? "--" : week ? "%d%%" : "%d", pct);
    text_set(l->number, text);
    text_set_color(l->number, warn ? STYLE_WARNING : STYLE_TEXT);
    if (l->sign != nullptr) {
        text_set(l->sign, pct < 0 ? "" : "%");
        text_set_color(l->sign, warn ? STYLE_WARNING : STYLE_TEXT);
        lv_obj_update_layout(l->number);
        int x = lv_obj_get_x_aligned(l->number) + (int)lv_obj_get_width(l->number) + SIGN_GAP;
        if (lv_obj_get_x_aligned(l->sign) != x) {
            lv_obj_set_x(l->sign, x);
        }
    }
    bool use24 = up.settings->v.time_fmt != TIME_FMT_12H;
    usage_page_reset(text, sizeof text, w, week, now, settings_zone(up.settings), offset, use24);
    text_set(l->reset, text);
    controls_bar_set(l->bar, pct < 0 ? 0 : pct, warn || run_out ? STYLE_HOT : STYLE_USAGE);
}

static void refresh_half(const half_t *h, const usage_service_t *s, int64_t now, int offset)
{
    char note[64];
    usage_estimate_text(note, sizeof note, s, now, settings_zone(up.settings), offset);
    refresh_limit(&h->session, &s->session, false, now, offset, false);
    refresh_limit(&h->week, &s->week, true, now, offset, note[0] != '\0');
    text_set(h->note, note);
}

/* The top line of a block: the status dot, the age of the numbers and the refresh icon. */
static void refresh_head(int i, int64_t now, uint32_t age_ms)
{
    const half_t          *h = &up.half[i];
    const usage_service_t *s = &up.rec.service[i];
    wait_t                *w = &up.wait[i];
    w->on = w->on && up.rec.linked && up.rec.answers[i] == w->answers && s->read_at <= w->read_at &&
            lv_tick_elaps(w->since) < WAIT_MS;

    usage_status_t status = usage_status(&up.rec, (usage_id_t)i, age_ms);
    controls_dot_set(h->dot, status != USAGE_STATUS_UNKNOWN,
                     status == USAGE_STATUS_DOWN ? STYLE_FAILED : status == USAGE_STATUS_PROBLEM ? STYLE_WARNING : STYLE_UP);
    char text[40] = "Updating";
    if (!w->on) {
        usage_age_words(text, sizeof text, s, now);
    }
    text_set(h->age, text);
    bool ready = up.rec.linked && !w->on;
    icon_set_color(h->reload, ready ? STYLE_TEXT : STYLE_TRACK);
    lv_obj_set_clickable(h->touch, ready);
}

void usage_page_on_refresh(void (*ask)(unsigned services, void *user), void *user)
{
    up.ask = ask;
    up.ask_user = user;
}

void usage_page_tap(usage_id_t id)
{
    if (!up.built || (up.shown & (1u << id)) == 0 || !up.rec.linked || up.wait[id].on || up.ask == nullptr) {
        return;
    }
    up.wait[id] = (wait_t){.on = true, .since = lv_tick_get(), .answers = up.rec.answers[id],
                           .read_at = up.rec.service[id].read_at};
    up.ask(1u << id, up.ask_user);
    icon_set_color(up.half[id].reload, STYLE_TRACK);
    text_set(up.half[id].age, "Updating");
    lv_obj_set_clickable(up.half[id].touch, false);
}

void usage_page_build(lv_obj_t *tile, settings_t *settings)
{
    up.settings = settings;
    up.built = up.have = false;
    up.time = (time_rec_t){.hour = -1};
    lv_obj_set_scrollable(tile, false);
    lv_obj_set_style_pad_all(tile, 0, 0);
    up.page = block_page_create(tile);
    LV_ASSERT_MSG(up.page != nullptr, "no memory for the AI usage page");
}

void usage_page_refresh(const store_t *store, uint32_t now_ms)
{
    if (up.page == nullptr) {
        return;
    }
    store_info_t info = {};
    bool heard = store_info(store, STORE_USAGE, now_ms, &info) && info.src != SRC_NONE;
    if (heard && (!up.have || up.version != info.version)) {
        up.have = store_read(store, STORE_USAGE, &up.rec, sizeof up.rec, now_ms, &info);
        up.version = info.version;
    }
    bool known = heard && up.have;
    char note[48] = "";
    if (known && usage_count(&up.rec) > 0) {
        usage_old_note(note, sizeof note, usage_age_s(&up.rec, info.age_ms));
    }
    shell_bar_note(PAGE_USAGE, note, note[0] != '\0');   /* also while hidden: the bar over the page depends on it */
    bool bar = shell_bar_on(PAGE_USAGE);
    if (up.built && bar == up.bar && !lv_obj_is_visible(up.page)) {
        return;
    }
    unsigned shown = 0;
    for (int i = 0; known && i < USAGE_SERVICES; i++) {
        shown |= up.rec.service[i].have ? 1u << i : 0;
    }
    if (!up.built || shown != up.shown || bar != up.bar) {
        up.shown = shown;
        up.bar = bar;
        up.built = true;
        build();
    }
    if (shown != 0) {
        int64_t now = usage_now(&up.rec, info.age_ms);
        (void)store_read(store, STORE_TIME, &up.time, sizeof up.time, now_ms, nullptr);
        int offset = usage_offset(&up.time, now);
        for (int i = 0; i < USAGE_SERVICES; i++) {
            if (shown & (1u << i)) {
                refresh_half(&up.half[i], &up.rec.service[i], now, offset);
                refresh_head(i, now, info.age_ms);
            }
        }
    }
}
