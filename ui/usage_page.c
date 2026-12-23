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
constexpr int NAME_Y = 45;
constexpr int PLAN_Y = 41;
constexpr int SESSION_Y = 130;        /* the baseline of the large number */
constexpr int SESSION_LABEL_Y = 92;
constexpr int SESSION_RESET_Y = 126;
constexpr int SESSION_BAR_Y = 150;
constexpr int WEEK_Y = 260;
constexpr int WEEK_LABEL_Y = 226;
constexpr int WEEK_RESET_Y = 260;
constexpr int WEEK_BAR_Y = 282;
constexpr int NOTE_Y = 344;
constexpr int BAR_H = 14;
constexpr int SIGN_GAP = 5;

typedef struct {
    lv_obj_t *number, *sign, *reset, *bar;
} limit_t;

typedef struct {
    limit_t   session, week;
    lv_obj_t *note;
    int       x;                       /* of the number */
} half_t;

static struct {
    settings_t *settings;
    lv_obj_t   *page;
    half_t      half[USAGE_SERVICES];  /* by service; unused when it has no numbers */
    unsigned    shown;                 /* bit n: service n has a block */
    bool        built;
    usage_rec_t rec;
    time_rec_t  time;
    uint16_t    version;
    bool        have;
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

static void build_half(half_t *h, usage_id_t id, layout_rect_t at)
{
    int left = at.x + PAD, right = at.x + at.w - PAD;
    h->x = left;
    words(left, at.y + NAME_Y, LV_TEXT_ALIGN_LEFT, STYLE_TITLE, STYLE_TEXT, usage_name(id));
    if (id == USAGE_CODEX) {
        words(right, at.y + PLAN_Y, LV_TEXT_ALIGN_RIGHT, STYLE_LABEL, STYLE_QUIET, "Codex");
    }
    h->session.number = words(left, at.y + SESSION_Y, LV_TEXT_ALIGN_LEFT, STYLE_VALUE, STYLE_TEXT, "");
    h->session.sign = words(left, at.y + SESSION_Y, LV_TEXT_ALIGN_LEFT, STYLE_TITLE, STYLE_TEXT, "%");
    words(right, at.y + SESSION_LABEL_Y, LV_TEXT_ALIGN_RIGHT, STYLE_LABEL, STYLE_QUIET, "5-hour limit");
    h->session.reset = words(right, at.y + SESSION_RESET_Y, LV_TEXT_ALIGN_RIGHT, STYLE_BODY, STYLE_TEXT, "");
    h->session.bar = bar_at(left, at.y + SESSION_BAR_Y, at.w - 2 * PAD);
    h->week.number = words(left, at.y + WEEK_Y, LV_TEXT_ALIGN_LEFT, STYLE_LARGE, STYLE_TEXT, "");
    h->week.sign = nullptr;
    words(right, at.y + WEEK_LABEL_Y, LV_TEXT_ALIGN_RIGHT, STYLE_LABEL, STYLE_QUIET, "Weekly limit");
    h->week.reset = words(right, at.y + WEEK_RESET_Y, LV_TEXT_ALIGN_RIGHT, STYLE_BODY, STYLE_TEXT, "");
    h->week.bar = bar_at(left, at.y + WEEK_BAR_Y, at.w - 2 * PAD);
    h->note = words(left, at.y + NOTE_Y, LV_TEXT_ALIGN_LEFT, STYLE_BODY, STYLE_WARNING, "");
}

static void build(void)
{
    lv_obj_clean(up.page);
    block_t blocks[USAGE_SERVICES];
    int     n = 0, shown = up.shown == 3 ? 2 : up.shown != 0 ? 1 : 0;
    if (shown == 0) {
        blocks[0] = (block_t){.at = GRID_PAGE, .look = BLOCK_NORMAL, .radius = GRID_BLOCK_RADIUS};
        state_view_message(up.page, &(state_view_message_t){
                                        .at = GRID_PAGE,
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
        layout_rect_t at = GRID_PAGE;
        if (shown == 2) {
            at.w = (int16_t)((GRID_PAGE.w - GRID_GAP) / 2);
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
    if (up.built && !lv_obj_is_visible(up.page)) {
        return;
    }
    unsigned shown = 0;
    for (int i = 0; known && i < USAGE_SERVICES; i++) {
        shown |= up.rec.service[i].have ? 1u << i : 0;
    }
    if (!up.built || shown != up.shown) {
        up.shown = shown;
        up.built = true;
        build();
    }
    char note[48] = "";
    if (shown != 0) {
        usage_old_note(note, sizeof note, usage_age_s(&up.rec, info.age_ms));
        int64_t now = usage_now(&up.rec, info.age_ms);
        (void)store_read(store, STORE_TIME, &up.time, sizeof up.time, now_ms, nullptr);
        int offset = usage_offset(&up.time, now);
        for (int i = 0; i < USAGE_SERVICES; i++) {
            if (shown & (1u << i)) {
                refresh_half(&up.half[i], &up.rec.service[i], now, offset);
            }
        }
    }
    shell_bar_note(PAGE_USAGE, note, note[0] != '\0');
}
