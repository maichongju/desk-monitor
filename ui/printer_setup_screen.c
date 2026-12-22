/* Setting up the printer from the Printer page: the open window with its QR code and its number, what is said when it closed
 * by itself, and the choice between several printers. The Settings page has its own (printer_setup_page.c). */
#include "printer_blocks.h"

#include <stdio.h>
#include <string.h>

#include "controls.h"
#include "layout.h"
#include "text.h"

/* The block with the steps, from its top left corner. */
constexpr int LEFT = 31;
constexpr int STEP_SIZE = 40;
constexpr int STEP_Y[] = {27, 83};
constexpr int WORDS_X = 87;
constexpr int WORDS_DOWN = 28;       /* from the top of a step to its baseline */
constexpr int NUMBER_Y = 244;
constexpr int NUMBER_GAP = 26;       /* between its halves */
constexpr int VALID_Y = 331;
constexpr int BUTTON_BOTTOM = 27;

/* A printer to choose, from the top left corner of its row. */
constexpr int ROW_H = 118;
constexpr int ROW_GAP = 10;
constexpr int ROW_ICON_X = 27;
constexpr int NAME_X = 85;
constexpr int NAME_Y = 55;
constexpr int MODEL_Y = 86;
constexpr int NAME_W = 860;
constexpr int STATE_RIGHT = 63;
constexpr int STATE_Y = 67;
constexpr int CHEVRON_RIGHT = 25;

static struct {
    printer_setup_t  *setup;
    printer_link_t   *link;
    char              url[96];
    printer_canvas_t *c;
    void            (*done)(bool saved);
    char              number[PRINTER_SETUP_CODE_LEN + 1];   /* on the screen; "" for the message of a closed window */
    lv_obj_t         *valid;
} su;

void printer_setup_screen_set(printer_setup_t *setup, const char *url, printer_link_t *link)
{
    su.setup = setup;
    su.link = link;
    snprintf(su.url, sizeof su.url, "%s", url != nullptr ? url : "");
}

bool printer_setup_screen_ready(void)
{
    return su.setup != nullptr;
}

/* ---- the window ---- */

static void show(void);

static void cancel_clicked(lv_event_t *e)
{
    (void)e;
    printer_setup_screen_close();
    su.done(false);
}

static void again_clicked(lv_event_t *e)
{
    (void)e;
    (void)printer_setup_open(su.setup);
    show();
}

static void build_step(int i, const char *digit, const char *words)
{
    const layout_rect_t at = GRID_PRINTER_SETUP;
    int x = at.x + LEFT, y = at.y + STEP_Y[i];
    lv_obj_t *circle = lv_obj_create(su.c->page);
    lv_obj_remove_style_all(circle);
    lv_obj_set_clickable(circle, false);
    lv_obj_set_pos(circle, x, y);
    lv_obj_set_size(circle, STEP_SIZE, STEP_SIZE);
    lv_obj_set_style_radius(circle, STEP_SIZE / 2, 0);
    lv_obj_set_style_bg_color(circle, STYLE_BUTTON, 0);
    lv_obj_set_style_bg_opa(circle, LV_OPA_COVER, 0);
    (void)printer_words(su.c, x + STEP_SIZE / 2, y + WORDS_DOWN, LV_TEXT_ALIGN_CENTER, STYLE_BODY, STYLE_TEXT, digit);
    (void)printer_words(su.c, at.x + WORDS_X, y + WORDS_DOWN, LV_TEXT_ALIGN_LEFT, STYLE_BODY, STYLE_TEXT, words);
}

/* The large digits have no space among them, so the halves stand apart by themselves. */
static void build_number(void)
{
    const layout_rect_t at = GRID_PRINTER_SETUP;
    constexpr size_t HALF = PRINTER_SETUP_CODE_LEN / 2;
    char half[HALF + 1] = {};
    int x = at.x + WORDS_X;
    for (size_t i = 0; i < 2; i++) {
        memcpy(half, su.number + i * HALF, HALF);
        (void)printer_words(su.c, x, at.y + NUMBER_Y, LV_TEXT_ALIGN_LEFT, STYLE_CODE, STYLE_TEXT, half);
        x += text_width(STYLE_CODE, half) + NUMBER_GAP;
    }
}

static void build_window(void)
{
    const layout_rect_t at = GRID_PRINTER_SETUP;
    printer_block(su.c, GRID_PRINTER_SETUP_QR, BLOCK_NORMAL, GRID_BLOCK_RADIUS);
    printer_block(su.c, at, BLOCK_NORMAL, GRID_BLOCK_RADIUS);
    const char *shown = strstr(su.url, "://");
    printer_qr(su.c, GRID_PRINTER_SETUP_QR, su.url, shown != nullptr ? shown + 3 : su.url);
    build_step(0, "1", "Scan the code with your phone, or open the address on a PC");
    build_step(1, "2", "Type this number there");
    build_number();
    su.valid = printer_words(su.c, at.x + LEFT, at.y + VALID_Y, LV_TEXT_ALIGN_LEFT, STYLE_BODY, STYLE_QUIET, "");
    lv_obj_t *cancel = controls_button(su.c->page, CONTROLS_NORMAL, CONTROLS_NO_ICON, "Cancel");
    lv_obj_set_pos(cancel, at.x + at.w - LEFT, at.y + at.h - BUTTON_BOTTOM - GRID_BUTTON_H);
    lv_obj_set_style_translate_x(cancel, lv_pct(-100), 0);   /* it ends there */
    lv_obj_add_event_cb(cancel, cancel_clicked, LV_EVENT_CLICKED, nullptr);
}

static void refresh_valid(void)
{
    if (su.valid != nullptr) {
        char text[24];
        printer_valid_note(text, sizeof text, printer_setup_seconds_left(su.setup));
        text_set(su.valid, text);
    }
}

static void show(void)
{
    snprintf(su.number, sizeof su.number, "%s", printer_setup_code(su.setup));
    su.valid = nullptr;
    printer_clear(su.c, false);
    if (su.number[0] != '\0') {
        build_window();
        refresh_valid();
    } else {
        printer_message_t message;
        printer_setup_message(su.setup->ended, &message);
        printer_message(su.c, &message, -1, again_clicked);
    }
    printer_show_blocks(su.c);
}

void printer_setup_screen_open(printer_canvas_t *c, void (*done)(bool saved))
{
    su.c = c;
    su.done = done;
    (void)printer_setup_open(su.setup);   /* without a window the screen says that it is closed */
    show();
}

void printer_setup_screen_refresh(void)
{
    const char *number = printer_setup_code(su.setup);   /* closes a window whose time is up */
    if (su.number[0] != '\0' && number[0] == '\0' && su.setup->ended == PRINTER_SETUP_ENDED_SAVED) {
        su.done(true);
    } else if (strcmp(number, su.number) != 0) {
        show();
    } else {
        refresh_valid();
    }
}

void printer_setup_screen_close(void)
{
    printer_setup_close(su.setup);
    su.number[0] = '\0';
}

/* ---- several printers ---- */

static void choose_clicked(lv_event_t *e)
{
    if (su.link != nullptr) {
        printer_link_choose(su.link, (int)(intptr_t)lv_event_get_user_data(e));
    }
}

void printer_try_again(void)
{
    if (su.link != nullptr) {
        printer_link_retry(su.link);
    }
}

void printer_choose_build(printer_canvas_t *c, const printer_link_rec_t *link)
{
    printer_rows_t rows;
    int n = LV_MIN(link->count, PRINTER_LINK_DEVICES_MAX), w = GRID_PAGE.w;
    printer_rows_begin(&rows, c, n, ROW_H, ROW_GAP);
    for (int i = 0; i < n; i++) {
        const printer_device_t *d = &link->dev[i];
        lv_obj_t *row = printer_rows_add(&rows, i, choose_clicked);
        lv_obj_align(icon_create(row, ICON_PRINTER, STYLE_ICON_36, STYLE_TEXT), LV_ALIGN_LEFT_MID, ROW_ICON_X, 0);
        lv_obj_t *name = text_create(row, STYLE_TITLE, STYLE_TEXT, d->name[0] != '\0' ? d->name : d->serial);
        text_limit(name, NAME_W);
        text_place(name, NAME_X, NAME_Y, LV_TEXT_ALIGN_LEFT);
        text_place(text_create(row, STYLE_LABEL, STYLE_QUIET, d->model), NAME_X, MODEL_Y, LV_TEXT_ALIGN_LEFT);
        text_place(text_create(row, STYLE_BODY, d->online ? STYLE_TEXT : STYLE_QUIET, d->online ? "Online" : "Offline"),
                   w - STATE_RIGHT, STATE_Y, LV_TEXT_ALIGN_RIGHT);
        lv_obj_align(icon_create(row, ICON_CHEV, STYLE_ICON_24, STYLE_QUIET), LV_ALIGN_RIGHT_MID, -CHEVRON_RIGHT, 0);
    }
}
