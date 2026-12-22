/* The warnings of the Printer page: the list, worst first, and one of them with the QR code of Bambu's page about it. */
#include "printer_blocks.h"

#include <stdio.h>

#include "layout.h"
#include "text.h"

/* A row of the list, from its top left corner. */
constexpr int ROW_H = 88;
constexpr int ROW_GAP = 8;
constexpr int ICON_X = 23;
constexpr int TITLE_X = 79;
constexpr int TITLE_Y = 38;
constexpr int WHERE_Y = 67;
constexpr int CODE_RIGHT = 65;       /* from the right end */
constexpr int CODE_Y = 51;
constexpr int CHEVRON_RIGHT = 21;

/* The block with one of them. */
constexpr int LEFT = 31;
constexpr int PART_Y = 49;
constexpr int NAME_Y = 111;
constexpr int SENTENCE_TOP = 137;
constexpr int SENTENCE_W = 800;
constexpr int SENTENCE_LINE_GAP = 8;
constexpr int SENTENCE_LINES = 5;
constexpr int NUMBER_Y = 344;

static struct {
    printer_canvas_t *c;
    printer_rows_t    rows;
    printer_alert_t   shown[PRINTER_HMS_MAX + 1];
    int               count;
    void            (*chosen)(int row);
    printer_alert_t   one;
    lv_obj_t         *number;
} wa;

static lv_color_t color_of(const printer_alert_t *a)
{
    return a->sev == HMS_FATAL ? STYLE_FAILED : a->sev == HMS_COMMON ? STYLE_QUIET : STYLE_WARNING;
}

/* ---- the list ---- */

static void row_clicked(lv_event_t *e)
{
    wa.chosen((int)(intptr_t)lv_event_get_user_data(e));
}

static void build_row(int i)
{
    const printer_alert_t *a = &wa.shown[i];
    lv_obj_t *row = printer_rows_add(&wa.rows, i, row_clicked);
    char text[64];
    lv_obj_align(icon_create(row, ICON_WARN, STYLE_ICON_36, color_of(a)), LV_ALIGN_LEFT_MID, ICON_X, 0);
    (void)hms_title(a, text, sizeof text);
    text_place(text_create(row, STYLE_BODY, STYLE_TEXT, text), TITLE_X, TITLE_Y, LV_TEXT_ALIGN_LEFT);
    (void)hms_where(a, text, sizeof text);
    text_place(text_create(row, STYLE_LABEL, STYLE_QUIET, text), TITLE_X, WHERE_Y, LV_TEXT_ALIGN_LEFT);
    int w = GRID_PAGE.w;
    text_place(text_create(row, STYLE_LABEL, STYLE_QUIET, a->code), w - CODE_RIGHT, CODE_Y, LV_TEXT_ALIGN_RIGHT);
    lv_obj_align(icon_create(row, ICON_CHEV, STYLE_ICON_24, STYLE_QUIET), LV_ALIGN_RIGHT_MID, -CHEVRON_RIGHT, 0);
}

static void build_rows(void)
{
    printer_clear(wa.c, false);
    printer_rows_begin(&wa.rows, wa.c, wa.count, ROW_H, ROW_GAP);
    for (int i = 0; i < wa.count; i++) {
        build_row(i);
    }
    printer_show_blocks(wa.c);
}

static void copy(const printer_alert_t *alerts, int n)
{
    wa.count = LV_MIN(n, PRINTER_HMS_MAX + 1);
    for (int i = 0; i < wa.count; i++) {
        wa.shown[i] = alerts[i];
    }
}

void printer_warnings_build(printer_canvas_t *c, const printer_alert_t *alerts, int n, void (*chosen)(int row))
{
    wa.c = c;
    wa.chosen = chosen;
    copy(alerts, n);
    build_rows();
}

void printer_warnings_refresh(const printer_alert_t *alerts, int n)
{
    bool same = n == wa.count;
    for (int i = 0; i < n && same; i++) {
        same = printer_alert_find(&wa.shown[i], 1, &alerts[i]) == 0;
    }
    if (same) {
        return;
    }
    int32_t scrolled = lv_obj_get_scroll_y(wa.rows.box);
    copy(alerts, n);
    build_rows();
    lv_obj_update_layout(wa.rows.box);
    int32_t most = wa.count * (ROW_H + ROW_GAP) - ROW_GAP - GRID_PAGE.h;
    lv_obj_scroll_to_y(wa.rows.box, LV_CLAMP(0, scrolled, LV_MAX(most, 0)), LV_ANIM_OFF);
}

/* ---- one of them ---- */

void printer_warning_build(printer_canvas_t *c, const printer_alert_t *alert)
{
    const layout_rect_t at = GRID_PRINTER_WARNING;
    int x = at.x + LEFT;
    char text[400];
    wa.one = *alert;
    printer_clear(c, false);
    printer_block(c, at, BLOCK_NORMAL, GRID_BLOCK_RADIUS);
    printer_block(c, GRID_PRINTER_WARNING_QR, BLOCK_NORMAL, GRID_BLOCK_RADIUS);
    (void)hms_where(alert, text, sizeof text);
    (void)printer_words(c, x, at.y + PART_Y, LV_TEXT_ALIGN_LEFT, STYLE_BODY, color_of(alert), text);
    (void)hms_title(alert, text, sizeof text);
    text_limit(printer_words(c, x, at.y + NAME_Y, LV_TEXT_ALIGN_LEFT, STYLE_SHORT, STYLE_TEXT, text), at.w - 2 * LEFT);
    (void)hms_detail(alert, text, sizeof text);
    lv_obj_t *sentence = text_create(c->page, STYLE_BODY, STYLE_TEXT, text);
    lv_obj_set_style_text_line_space(sentence, SENTENCE_LINE_GAP, 0);
    lv_label_set_long_mode(sentence, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_pos(sentence, x, at.y + SENTENCE_TOP);
    lv_obj_set_size(sentence, SENTENCE_W, SENTENCE_LINES * (lv_font_get_line_height(STYLE_BODY.font) + SENTENCE_LINE_GAP));
    wa.number = printer_words(c, x, at.y + NUMBER_Y, LV_TEXT_ALIGN_LEFT, STYLE_LABEL, STYLE_QUIET, "");
    printer_warning_refresh(true);
    (void)hms_url(alert, text, sizeof text);
    printer_qr(c, GRID_PRINTER_WARNING_QR, text, "Scan to read more at Bambu");
    printer_show_blocks(c);
}

void printer_warning_refresh(bool reported)
{
    char text[64];
    snprintf(text, sizeof text, reported ? "Code %s" : "Code %s, no longer reported", wa.one.code);
    text_set(wa.number, text);
}
