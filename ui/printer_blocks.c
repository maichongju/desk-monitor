/* What the pieces of the Printer page share (printer_blocks.h). */
#include "printer_blocks.h"

#include <string.h>

#include "layout.h"
#include "state_view.h"
#include "text.h"

/* The white square leaves about three modules free around the code. */
constexpr int QR_BOX = 278;
constexpr int QR_SIZE = 240;
constexpr int QR_TOP = 24;
constexpr int CAPTION_UP = 26;       /* its baseline above the bottom of the block */
constexpr int CAPTION_PAD = 16;

void printer_clear(printer_canvas_t *c, bool old)
{
    lv_obj_clean(c->page);
    c->count = 0;
    c->old = old;
}

static void add(printer_canvas_t *c, block_t block)
{
    LV_ASSERT_MSG(c->count < BLOCK_MAX, "too many blocks on the Printer page");
    c->blocks[c->count++] = block;
}

void printer_block(printer_canvas_t *c, layout_rect_t at, block_look_t look, int radius)
{
    add(c, (block_t){.at = at, .look = look, .radius = (uint8_t)radius, .dim = c->old});
}

void printer_shape(printer_canvas_t *c, int x, int y, int w, int h)
{
    add(c, state_view_shape(x, y, w, h, false));
}

void printer_show_blocks(printer_canvas_t *c)
{
    block_page_set(c->page, c->blocks, (size_t)c->count);
}

lv_color_t printer_ink(const printer_canvas_t *c, lv_color_t color)
{
    return c->old ? style_dim(color, STYLE_BACKGROUND) : color;
}

lv_obj_t *printer_words(const printer_canvas_t *c, int x, int baseline, lv_text_align_t align, style_text_t style,
                        lv_color_t color, const char *text)
{
    lv_obj_t *label = text_create(c->page, style, printer_ink(c, color), text);
    text_place(label, x, baseline, align);
    return label;
}

lv_obj_t *printer_icon(const printer_canvas_t *c, int x, int y, icon_t icon, style_icon_t size, lv_color_t color)
{
    lv_obj_t *image = icon_create(c->page, icon, size, printer_ink(c, color));
    lv_obj_set_pos(image, x, y);
    return image;
}

void printer_set_x(lv_obj_t *obj, int x)
{
    if (lv_obj_get_x_aligned(obj) != x) {
        lv_obj_set_x(obj, x);
    }
}

/* ---- a list ---- */

void printer_rows_begin(printer_rows_t *rows, printer_canvas_t *c, int count, int row_h, int gap)
{
    const layout_rect_t at = GRID_PAGE;
    *rows = (printer_rows_t){.c = c, .row_h = row_h, .gap = gap, .scrolls = count * (row_h + gap) - gap > at.h};
    rows->box = lv_obj_create(c->page);
    lv_obj_remove_style_all(rows->box);
    lv_obj_set_pos(rows->box, at.x, at.y);
    lv_obj_set_size(rows->box, at.w, at.h);
    lv_obj_set_clickable(rows->box, rows->scrolls);
    lv_obj_set_scrollable(rows->box, rows->scrolls);
    lv_obj_set_scroll_dir(rows->box, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(rows->box, LV_SCROLLBAR_MODE_OFF);
}

lv_obj_t *printer_rows_add(printer_rows_t *rows, int i, lv_event_cb_t clicked)
{
    const layout_rect_t page = GRID_PAGE;
    layout_rect_t at = {0, (int16_t)(i * (rows->row_h + rows->gap)), page.w, (int16_t)rows->row_h};
    lv_obj_t *row;
    if (rows->scrolls) {
        row = block_create(rows->box, at, BLOCK_NORMAL, GRID_TILE_RADIUS);
    } else {
        printer_block(rows->c, (layout_rect_t){page.x, (int16_t)(page.y + at.y), at.w, at.h}, BLOCK_NORMAL, GRID_TILE_RADIUS);
        row = lv_obj_create(rows->box);
        lv_obj_remove_style_all(row);
        lv_obj_set_scrollable(row, false);
        lv_obj_set_pos(row, at.x, at.y);
        lv_obj_set_size(row, at.w, at.h);
    }
    lv_obj_set_clickable(row, true);
    lv_obj_add_event_cb(row, clicked, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    return row;
}

/* ---- the QR code and the message ---- */

void printer_qr(printer_canvas_t *c, layout_rect_t at, const char *text, const char *caption)
{
    lv_obj_t *box = lv_obj_create(c->page);
    lv_obj_remove_style_all(box);
    lv_obj_set_scrollable(box, false);
    lv_obj_set_clickable(box, false);
    lv_obj_set_pos(box, at.x + (at.w - QR_BOX) / 2, at.y + QR_TOP);
    lv_obj_set_size(box, QR_BOX, QR_BOX);
    lv_obj_set_style_radius(box, GRID_ROW_RADIUS, 0);
    lv_obj_set_style_bg_color(box, STYLE_QR_LIGHT, 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_t *code = lv_qrcode_create(box);
    lv_qrcode_set_size(code, QR_SIZE);
    lv_qrcode_set_dark_color(code, STYLE_QR_DARK);
    lv_qrcode_set_light_color(code, STYLE_QR_LIGHT);
    (void)lv_qrcode_update(code, text, (uint32_t)strlen(text));
    lv_obj_center(code);
    lv_obj_t *under = printer_words(c, at.x + at.w / 2, at.y + at.h - CAPTION_UP, LV_TEXT_ALIGN_CENTER, STYLE_LABEL,
                                    STYLE_QUIET, caption);
    text_limit(under, at.w - 2 * CAPTION_PAD);
}

void printer_message(printer_canvas_t *c, const printer_message_t *message, int icon, lv_event_cb_t clicked)
{
    const layout_rect_t at = layout_grid(c->bar)->page;   /* a state of the page, or of the setup over it */
    printer_block(c, at, BLOCK_NORMAL, GRID_BLOCK_RADIUS);
    (void)state_view_message(c->page, &(state_view_message_t){.at = at,
                                                              .sentence = message->sentence,
                                                              .hint = message->hint,
                                                              .button = clicked != nullptr ? message->button : nullptr,
                                                              .icon = icon,
                                                              .on_click = clicked});
}
