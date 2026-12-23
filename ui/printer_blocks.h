/* The pieces of the Printer page: a print, the units of a printer that has nothing to do, the warnings and the setup. They
 * share one block page and take turns on it. printer_page.c decides whose turn it is; only these files use this. Each
 * `_build` adds its blocks to the canvas and its parts to the page; each `_refresh` may be called on every tick, it compares
 * first. */
#ifndef PRINTER_BLOCKS_H
#define PRINTER_BLOCKS_H

#include "block.h"
#include "printer/plate_pic.h"
#include "printer/printer_view.h"
#include "style.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    lv_obj_t *page;
    block_t   blocks[BLOCK_MAX];
    int       count;
    bool      old;      /* everything half as strong */
    bool      bar;      /* the title bar stands over it */
} printer_canvas_t;

/* ---- helpers, in printer_blocks.c ---- */

void printer_clear(printer_canvas_t *c, bool old);   /* takes everything off the page */
void printer_block(printer_canvas_t *c, layout_rect_t at, block_look_t look, int radius);
void printer_shape(printer_canvas_t *c, int x, int y, int w, int h);
void printer_show_blocks(printer_canvas_t *c);

/* A colour as it is written: half as strong on old data. */
lv_color_t printer_ink(const printer_canvas_t *c, lv_color_t color);
lv_obj_t  *printer_words(const printer_canvas_t *c, int x, int baseline, lv_text_align_t align, style_text_t style,
                         lv_color_t color, const char *text);
lv_obj_t  *printer_icon(const printer_canvas_t *c, int x, int y, icon_t icon, style_icon_t size, lv_color_t color);
void       printer_set_x(lv_obj_t *obj, int x);   /* compares first */

/* A list over the whole page: rows of `row_h` with `gap` between them. While they fit they are part of the still picture;
 * more of them scroll, and then each draws its own block. */
typedef struct {
    printer_canvas_t *c;
    lv_obj_t         *box;
    int               row_h, gap;
    bool              scrolls;
} printer_rows_t;

void printer_rows_begin(printer_rows_t *rows, printer_canvas_t *c, int count, int row_h, int gap);

/* Row `i`, for its icons and words. `clicked` gets LV_EVENT_CLICKED with `i` as its user data. */
lv_obj_t *printer_rows_add(printer_rows_t *rows, int i, lv_event_cb_t clicked);

/* `text` as a QR code on a white square, in the middle of the upper part of `at`, and a caption under it. */
void printer_qr(printer_canvas_t *c, layout_rect_t at, const char *text, const char *caption);

/* A full-width message; nullptr as `clicked` leaves the button out. */
void printer_message(printer_canvas_t *c, const printer_message_t *message, int icon, lv_event_cb_t clicked);

/* ---- the picture of the plate, in printer_picture.c ---- */

void printer_picture_set_source(const plate_pic_t *source);

/* In the middle of `at`. The PNG is decoded once and kept small, so a new layout only copies it. */
void printer_picture_build(printer_canvas_t *c, layout_rect_t at);

/* `faint`: nothing is being made of it now. Returns whether there is a picture. */
bool printer_picture_refresh(bool faint);

/* ---- the picture block and the progress block, in printer_print.c ---- */

void printer_print_build(printer_canvas_t *c, layout_rect_t at, const printer_progress_t *p);
void printer_print_refresh(const printer_rec_t *r, printer_view_state_t state, const printer_progress_t *p);
void printer_print_shapes(printer_canvas_t *c);   /* while loading, after the blocks */

/* ---- filament, in printer_filament.c ---- */

/* `slots` 0 while loading. */
void printer_filament_build(printer_canvas_t *c, int slots, bool header);
void printer_filament_refresh(const printer_rec_t *r, const printer_unit_t *units, int n, int shown, bool warning);
void printer_filament_shapes(printer_canvas_t *c);

/* All units at once, a tile each. */
void printer_units_build(printer_canvas_t *c, const printer_tile_t *tiles, int n);
void printer_units_refresh(const printer_tile_t *tiles, int n);

/* ---- temperatures, in printer_temperatures.c ---- */

void printer_temperatures_build(printer_canvas_t *c, bool chamber);
void printer_temperatures_refresh(const printer_rec_t *r, bool fahrenheit);
void printer_temperatures_shapes(printer_canvas_t *c);

/* "Ready" with the temperatures under it, beside the tiles of the units. */
void printer_ready_build(printer_canvas_t *c, bool chamber, const printer_progress_t *p);

/* ---- warnings, in printer_warnings.c ---- */

/* `alerts` worst first; `chosen` runs with the number of the row that was tapped. */
void printer_warnings_build(printer_canvas_t *c, const printer_alert_t *alerts, int n, void (*chosen)(int row));

/* Builds the list again, at the same place, when the printer reports something else. */
void printer_warnings_refresh(const printer_alert_t *alerts, int n);

void printer_warning_build(printer_canvas_t *c, const printer_alert_t *alert);
void printer_warning_refresh(bool reported);   /* false: the printer does not report it any more */

/* ---- setup, in printer_setup_screen.c ---- */

/* `setup` and `link` must outlive the UI; `url` is copied. */
void printer_setup_screen_set(printer_setup_t *setup, const char *url, printer_link_t *link);
bool printer_setup_screen_ready(void);
bool printer_setup_screen_code_shown(void);   /* the setup window is open */

/* Opens a setup window and shows it. `done` runs when it is over: cancelled, or `saved`. */
void printer_setup_screen_open(printer_canvas_t *c, void (*done)(bool saved));
void printer_setup_screen_refresh(void);
void printer_setup_screen_close(void);   /* the window too */

/* One of several printers: a tap tells the link. */
void printer_choose_build(printer_canvas_t *c, const printer_link_rec_t *link);
void printer_try_again(void);            /* the link asks Bambu now */

#ifdef __cplusplus
}
#endif
#endif
