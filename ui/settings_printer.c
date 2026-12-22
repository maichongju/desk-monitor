/* Printer, a category of Settings: the printer that is set up, signing in, and choosing among several. The setup screen
 * and the list of printers are those of the Printer page (printer_setup_screen.c). */
#include "settings_blocks.h"

#include <stdio.h>

#include "printer_blocks.h"
#include "settings_view.h"
#include "text.h"

static struct {
    printer_setup_t   *setup;
    const store_t     *store;
    printer_link_rec_t link;          /* the latest */
    bool               have_link;
    uint16_t           link_version;
    uint16_t           loaded_version;   /* of the record when the saved printer was last read */
    uint32_t           revision;      /* on screen */
    bool               asking;        /* whether to remove the printer */
    printer_canvas_t   canvas;        /* a smaller screen */
} pr;

void settings_page_set_printer(printer_setup_t *setup, const store_t *store)
{
    pr.setup = setup;
    pr.store = store;
    store_info_t info = {};
    pr.loaded_version = store_info(store, STORE_PRINTER_LINK, lv_tick_get(), &info) ? info.version : 0;
}

/* True when the link has said something new. It may have found the name, which it saves where the setup reads it. */
static bool read_link(void)
{
    store_info_t info = {};
    uint32_t now = lv_tick_get();
    if (!store_info(pr.store, STORE_PRINTER_LINK, now, &info) || (pr.have_link && info.version == pr.link_version)) {
        return false;
    }
    bool have = info.src != SRC_NONE && store_read(pr.store, STORE_PRINTER_LINK, &pr.link, sizeof pr.link, now, nullptr);
    if (!have && !pr.have_link) {
        return false;
    }
    pr.have_link = have;
    pr.link_version = info.version;
    if (info.version != pr.loaded_version) {
        pr.loaded_version = info.version;
        printer_setup_refresh(pr.setup);
    }
    return true;
}

/* ---- the smaller screens ---- */

static void setup_done(bool saved)
{
    (void)saved;
    settings_screen_close();
}

static void setup_closed(void)
{
    printer_setup_screen_close();
}

static void setup_clicked(lv_event_t *e)
{
    (void)e;
    static const settings_screen_t SCREEN = {.refresh = printer_setup_screen_refresh, .closed = setup_closed};
    if (printer_setup_screen_ready()) {
        pr.canvas = (printer_canvas_t){.page = settings_screen_open("Set up printer", &SCREEN)};
        printer_setup_screen_open(&pr.canvas, setup_done);
    }
}

static void show_choices(void)
{
    printer_clear(&pr.canvas, false);
    printer_choose_build(&pr.canvas, &pr.link);
    printer_show_blocks(&pr.canvas);
}

static void choose_refresh(void)
{
    if (!read_link()) {
        return;
    }
    if (pr.have_link && pr.link.state == PRINTER_LINK_CHOOSE) {
        show_choices();
    } else {
        settings_screen_close();   /* one was chosen */
    }
}

static void choose_clicked(lv_event_t *e)
{
    (void)e;
    static const settings_screen_t SCREEN = {.refresh = choose_refresh};
    pr.canvas = (printer_canvas_t){.page = settings_screen_open("Choose your printer", &SCREEN)};
    show_choices();
}

/* ---- the pane ---- */

static void retry_clicked(lv_event_t *e)
{
    (void)e;
    printer_try_again();
}

static void ask(bool on)
{
    pr.asking = on;
    settings_pane_redraw();
}

static void remove_clicked(lv_event_t *e)
{
    (void)e;
    ask(true);
}

static void keep_clicked(lv_event_t *e)
{
    (void)e;
    ask(false);
}

static void sure_clicked(lv_event_t *e)
{
    (void)e;
    printer_setup_forget(pr.setup);
    ask(false);
}

static void add_first(lv_obj_t *pane)
{
    settings_printer_row_t first;
    settings_view_printer(&pr.setup->creds, pr.have_link ? &pr.link : nullptr, &first);
    lv_obj_t *row = settings_row(pane, first.name, first.note);
    if (first.status != nullptr) {
        (void)settings_value(row, first.status);
    }
    if (first.offer == SETTINGS_PRINTER_CHOOSE) {
        (void)settings_button(row, CONTROLS_MAIN_ROW, CONTROLS_NO_ICON, "Choose", choose_clicked);
    } else if (first.offer == SETTINGS_PRINTER_RETRY) {
        (void)settings_button(row, CONTROLS_NORMAL, CONTROLS_NO_ICON, "Try again", retry_clicked);
    }
}

static void build(lv_obj_t *pane)
{
    if (pr.setup == nullptr) {
        return;
    }
    (void)read_link();
    pr.revision = pr.setup->revision;
    if (!pr.setup->creds.set) {
        (void)settings_button(settings_row(pane, "No printer set up", "Bambu Lab printers only"), CONTROLS_MAIN_ROW,
                              CONTROLS_NO_ICON, "Set up printer", setup_clicked);
        return;
    }
    add_first(pane);
    /* The link asks which printer only after a new sign-in. */
    bool several = pr.have_link && pr.link.count > 1;
    (void)settings_button(settings_row(pane, "Sign in again", several ? "Also lets you choose another printer" : nullptr),
                          CONTROLS_NORMAL, CONTROLS_NO_ICON, "Set up", setup_clicked);
    if (pr.asking) {
        char question[PRINTER_NAME_MAX + 16];
        const char *name = pr.setup->creds.name;
        snprintf(question, sizeof question, "Remove %s?", name[0] != '\0' ? name : "this printer");
        settings_ask_row(pane, question, "You will need to sign in to add it again", "Remove", keep_clicked, sure_clicked);
    } else {
        (void)settings_button(settings_row(pane, "Remove this printer", nullptr), CONTROLS_DANGER, CONTROLS_NO_ICON, "Remove",
                              remove_clicked);
    }
}

static void leave(void)
{
    pr.asking = false;
}

static void refresh(void)
{
    if (pr.setup != nullptr && (read_link() || pr.setup->revision != pr.revision)) {
        settings_pane_redraw();
    }
}

const settings_pane_t SETTINGS_PANE_PRINTER = {.build = build, .leave = leave, .refresh = refresh};
