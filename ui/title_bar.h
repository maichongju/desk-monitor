/* The title bar of every page but Home (docs/v2-guide.md, section 2): back arrow and page name at the left, clock at the
 * right, a short note in the centre. There is one, over the pages; shell.c owns it. Only the "ui" task may call these. */
#ifndef TITLE_BAR_H
#define TITLE_BAR_H

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/* `on_back` runs when the arrow or the name is tapped. */
lv_obj_t *title_bar_create(lv_obj_t *parent, void (*on_back)(void));

void title_bar_show(bool on);
void title_bar_set_name(const char *name);
void title_bar_set_clock(const char *time);

/* "" for no note; `warn` gives it the orange clock of old data. */
void title_bar_set_note(const char *text, bool warn);

/* A printer warning in the centre, in place of a note: "" for none. `notice` is quiet, else it is orange. `on_tap` runs when
 * it is tapped. */
void title_bar_set_alert(const char *text, bool notice, void (*on_tap)(void));

/* Hides all of it, the bar itself stays: an edit mode puts its own controls there. */
void title_bar_clear(bool on);

#ifdef DASH_DEV_BUILD
/* Developer builds only: a readout left of the clock. */
void title_bar_set_dev(const char *text);
#endif

#ifdef __cplusplus
}
#endif
#endif
