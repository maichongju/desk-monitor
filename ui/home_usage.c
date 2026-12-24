/* Home: the AI usage block, a row for each service that has numbers: its name, when the shown limit resets, how much is
 * used and a bar. Which limit that is and when it is amber is in core/system/usage.h. */
#include "home_blocks.h"

#include <stdio.h>
#include <string.h>

#include "controls.h"
#include "text.h"

/* In the block, from its top left corner; a second row is ROW_H lower. */
constexpr int PAD = 22;
constexpr int NAME_Y = 41;
constexpr int PERCENT_Y = 43;
constexpr int BAR_Y = 58;
constexpr int BAR_H = 10;
constexpr int ROW_H = 74;
constexpr int RESET_RIGHT = 99;    /* from the right edge: left of the percentage */
constexpr int NAME_GAP = 10;
constexpr int DOT = 8;             /* the status, only when something is wrong */
constexpr int DOT_GAP = 7;         /* after the name, less where the reset words come near */
constexpr int DOT_UP = 12;         /* its top above the name's baseline */

static struct {
    struct {
        lv_obj_t *reset, *percent, *bar, *dot;
        int        name_end, words_end;   /* in the page */
        usage_id_t id;
        int        room;           /* for the reset words */
    } row[USAGE_SERVICES];
    int  count;
    bool old;
} hu;

void home_usage_build(home_canvas_t *c, layout_rect_t at, home_data_t data, const usage_rec_t *usage)
{
    home_ink_t ink = home_ink(data, STYLE_QUIET);
    hu.old = data == HOME_DATA_OLD;
    hu.count = 0;
    home_block(c, at, BLOCK_NORMAL, GRID_BLOCK_RADIUS, hu.old);
    int top = at.y + (usage_count(usage) == 1 ? ROW_H / 2 : 0);
    for (int i = 0; i < USAGE_SERVICES; i++) {
        if (!usage->service[i].have) {
            continue;
        }
        int y = top + hu.count * ROW_H;
        lv_obj_t *name = home_words(c, at.x + PAD, y + NAME_Y, LV_TEXT_ALIGN_LEFT, STYLE_BODY, ink.text);
        text_set(name, usage_name((usage_id_t)i));
        hu.row[hu.count].id = (usage_id_t)i;
        hu.row[hu.count].room = at.w - RESET_RIGHT - PAD - text_width(STYLE_BODY, usage_name((usage_id_t)i)) - NAME_GAP;
        hu.row[hu.count].reset = home_words(c, at.x + at.w - RESET_RIGHT, y + NAME_Y - 1, LV_TEXT_ALIGN_RIGHT, STYLE_LABEL, ink.quiet);
        hu.row[hu.count].percent = home_words(c, at.x + at.w - PAD, y + PERCENT_Y, LV_TEXT_ALIGN_RIGHT, STYLE_TITLE, ink.text);
        lv_obj_t *bar = controls_bar(c->page, at.w - 2 * PAD, 0, STYLE_USAGE);
        controls_bar_set_height(bar, BAR_H);
        lv_obj_set_pos(bar, at.x + PAD, y + BAR_Y);
        hu.row[hu.count].bar = bar;
        hu.row[hu.count].name_end = at.x + PAD + text_width(STYLE_BODY, usage_name((usage_id_t)i));
        hu.row[hu.count].words_end = at.x + at.w - RESET_RIGHT;
        hu.row[hu.count].dot = controls_dot(c->page, DOT);
        lv_obj_set_y(hu.row[hu.count].dot, y + NAME_Y - DOT_UP);
        hu.count++;
    }
}

void home_usage_refresh(const usage_rec_t *usage, uint32_t age_ms, const time_rec_t *time, const char *zone, bool use24)
{
    int64_t now = usage_now(usage, age_ms);
    int offset = usage_offset(time, now);
    char words[USAGE_SERVICES][40];
    bool short_words = false;
    for (int i = 0; i < hu.count; i++) {
        const usage_service_t *s = &usage->service[hu.row[i].id];
        bool week = usage_shows_week(s, now);
        const usage_window_t *w = week ? &s->week : &s->session;
        int  pct = usage_pct(w, now);
        bool warn = pct >= USAGE_WARN_PCT;
        lv_color_t loud = warn ? STYLE_WARNING : STYLE_TEXT, quiet = warn ? STYLE_WARNING : STYLE_QUIET;
        style_ramp_t ramp = warn ? STYLE_HOT : STYLE_USAGE;
        if (hu.old) {
            loud = style_dim(loud, STYLE_BACKGROUND);
            quiet = style_dim(quiet, STYLE_BACKGROUND);
            ramp = style_dim_ramp(ramp, STYLE_BACKGROUND);
        }
        usage_home_reset(words[i], sizeof words[i], w, week, now, zone, offset, use24);
        short_words |= text_width(STYLE_LABEL, words[i]) > hu.row[i].room;
        text_set(hu.row[i].reset, words[i]);
        text_set_color(hu.row[i].reset, quiet);
        char percent[8];
        snprintf(percent, sizeof percent, pct < 0 ? "--" : "%d%%", pct);
        text_set(hu.row[i].percent, percent);
        text_set_color(hu.row[i].percent, loud);
        controls_bar_set(hu.row[i].bar, pct < 0 ? 0 : pct, ramp);
    }
    /* A 12 hour time beside a long name does not fit: then both rows show the time alone, which says enough. */
    for (int i = 0; short_words && i < hu.count; i++) {
        if (strncmp(words[i], "Resets ", 7) == 0) {
            text_set(hu.row[i].reset, words[i] + 7);
        }
    }
    /* The status dot moves nothing: it takes the room that is left between the name and the words. */
    for (int i = 0; i < hu.count; i++) {
        usage_status_t status = usage_status(usage, hu.row[i].id, age_ms);
        if (usage_status_bad(status)) {
            const char *shown = lv_label_get_text(hu.row[i].reset);
            int x = hu.row[i].name_end + DOT_GAP;
            int most = hu.row[i].words_end - text_width(STYLE_LABEL, shown) - 4 - DOT;
            x = x < most ? x : most;
            x = x > hu.row[i].name_end + 2 ? x : hu.row[i].name_end + 2;
            lv_obj_set_x(hu.row[i].dot, x);
        }
        lv_color_t color = status == USAGE_STATUS_DOWN ? STYLE_FAILED : STYLE_WARNING;
        controls_dot_set(hu.row[i].dot, usage_status_bad(status), hu.old ? style_dim(color, STYLE_BACKGROUND) : color);
    }
}
