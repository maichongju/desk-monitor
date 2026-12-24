/* What covers the whole screen: nothing but black (Screen off) or the bedside clock (docs/v2-guide.md, section 7). A cover
 * takes the touch that sends it away, so nothing under it is tapped. shell.c decides when. Only the "ui" task may call
 * these. */
#ifndef COVER_H
#define COVER_H

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum : uint8_t { COVER_NONE, COVER_OFF, COVER_BEDSIDE } cover_kind_t;

/* `on_touch` runs when a cover was touched, after it is gone. */
void cover_create(lv_obj_t *parent, void (*on_touch)(cover_kind_t was));

void cover_show(cover_kind_t kind);
cover_kind_t cover_shown(void);

/* The words of the bedside clock: "23:40" and "Tuesday 22 December". */
void cover_set_time(const char *time, const char *date);

#ifdef __cplusplus
}
#endif
#endif
