/* What a block or a page shows when there is no data yet, old data or none (docs/v2-guide.md, section 7). Only the "ui"
 * task may call these. */
#ifndef STATE_VIEW_H
#define STATE_VIEW_H

#include "block.h"
#include "style.h"

#ifdef __cplusplus
extern "C" {
#endif

/* First start: a grey shape where something will stand. Add it to the page's blocks, after the block it lies on. */
static inline block_t state_view_shape(int x, int y, int w, int h, bool on_weather)
{
    return (block_t){.at = {(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h},
                     .look = on_weather ? BLOCK_SHAPE_WEATHER : BLOCK_SHAPE,
                     .radius = 10};
}

/* Old data: an orange clock and the age ("Updated 35 min ago"). Hidden while `text` is nullptr. The content itself is
 * dimmed with block_t.dim, style_dim() and the `dim` or `old` of the charts, rings and weather pictures. */
lv_obj_t *state_view_old(lv_obj_t *parent, const char *text);
void state_view_old_set(lv_obj_t *note, const char *text);

/* No source: a sentence in 80 px, a line that says what to do, and at the right a button or a large icon. */
typedef struct {
    layout_rect_t at;           /* the block it fills; the block itself is the page's */
    const char   *sentence;
    const char   *hint;
    const char   *button;       /* nullptr for none; `on_click` gets LV_EVENT_CLICKED with `user` */
    int           icon;         /* shown when there is no button; -1 for none */
    lv_event_cb_t on_click;
    void         *user;
} state_view_message_t;

lv_obj_t *state_view_message(lv_obj_t *parent, const state_view_message_t *message);

/* Nothing to show: "No planes nearby" and a second line, in the middle of a block. */
lv_obj_t *state_view_nothing(lv_obj_t *parent, layout_rect_t at, const char *sentence, const char *hint);

#ifdef __cplusplus
}
#endif
#endif
