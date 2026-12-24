/* What the pieces of the Settings page share. settings_page.c has the block page, the names at the left and the timer; each
 * category builds its rows into the pane at the right, and the smaller screens take the whole page in turn. Only these files
 * use this. */
#ifndef SETTINGS_BLOCKS_H
#define SETTINGS_BLOCKS_H

#include "block.h"
#include "controls.h"
#include "layout.h"
#include "settings_page.h"
#include "style.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- settings_page.c ---- */

/* A category. Everything but `build` may be nullptr. */
typedef struct {
    void (*build)(lv_obj_t *pane);       /* its rows, into the empty pane */
    void (*enter)(void);                 /* its name was tapped */
    void (*leave)(void);                 /* another was, or Settings closes */
    void (*refresh)(void);               /* ten times a second while it is on screen: compares first */
    void (*changed)(const char *key);    /* a setting changed, here or elsewhere, while it is on screen */
} settings_pane_t;

/* A smaller screen over the whole page. */
typedef struct {
    void (*refresh)(void);               /* ten times a second; may be nullptr */
    void (*closed)(void);                /* it goes: the arrow, settings_screen_close() or Settings closes; may be nullptr */
} settings_screen_t;

settings_t *settings_shown(void);
bool        settings_use24(void);

/* The pane is built again, soon and without losing its place: a row came or went, or its words changed. */
void settings_pane_redraw(void);

/* The pairing window is open (settings_pc.c). */
bool settings_pc_code_shown(void);

/* Empties the page for a screen and returns it. `title` must outlive the screen. */
lv_obj_t *settings_screen_open(const char *title, const settings_screen_t *screen);
void      settings_screen_close(void);   /* back to the pane */

/* A quiet note in the title bar; `text` must outlive the screen. Call it again when the text changed. */
void settings_screen_note(const char *text);

/* The blocks of a screen: start, add each, then show. Only those that changed are drawn. */
void settings_blocks_start(void);
void settings_blocks_add(layout_rect_t at, int radius);
void settings_blocks_show(void);

/* The next row of the pane, as controls_row() makes it. */
lv_obj_t *settings_row(lv_obj_t *pane, const char *name, const char *note);

/* The row asks before something is removed: Cancel, and the answer in red. */
void settings_ask_row(lv_obj_t *pane, const char *question, const char *note, const char *answer, lv_event_cb_t cancelled,
                      lv_event_cb_t answered);

lv_obj_t *settings_button(lv_obj_t *row, controls_look_t look, int icon, const char *text, lv_event_cb_t clicked);
lv_obj_t *settings_value(lv_obj_t *row, const char *text);   /* quiet words at the right */

/* ---- the categories ---- */

extern const settings_pane_t SETTINGS_PANE_WIFI;      /* settings_wifi.c */
extern const settings_pane_t SETTINGS_PANE_DISPLAY;   /* settings_panes.c, down to Flights */
extern const settings_pane_t SETTINGS_PANE_TIME;
extern const settings_pane_t SETTINGS_PANE_UNITS;
extern const settings_pane_t SETTINGS_PANE_HOME;
extern const settings_pane_t SETTINGS_PANE_STOCKS;
extern const settings_pane_t SETTINGS_PANE_FLIGHTS;
extern const settings_pane_t SETTINGS_PANE_PAGES;     /* settings_pages.c */
extern const settings_pane_t SETTINGS_PANE_PC;        /* settings_pc.c */
extern const settings_pane_t SETTINGS_PANE_PRINTER;   /* settings_printer.c */
extern const settings_pane_t SETTINGS_PANE_ABOUT;
extern const settings_pane_t SETTINGS_PANE_DEVELOPER;   /* settings_panes.c */

/* The memory card as About says it (settings_view_card). settings_panes.c */
void settings_card_text(char *buf, size_t cap);

const char *settings_wifi_address(void);   /* of this device; nullptr without a connection. settings_wifi.c */

/* ---- the smaller screens ---- */

void settings_city_open(city_search_t *search, const char *typed);   /* `typed` is searched for at once; nullptr for none */
void settings_wifi_join_open(wifi_t *wifi, const char *ssid);        /* nullptr: a network that hides its name */
void settings_range_open(const char *from_key, const char *to_key, const char *title, const char *word);
void settings_time_open(manual_clock_t *clock);

#ifdef __cplusplus
}
#endif
#endif
