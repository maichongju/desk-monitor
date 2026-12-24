#include "top_bar.h"

void top_bar_reset(top_bar_t *b, bool shown, uint32_t now_ms)
{
    *b = (top_bar_t){.shown = shown, .warning = shown, .since = now_ms};
}

bool top_bar_step(top_bar_t *b, const top_bar_in_t *in, uint32_t now_ms)
{
    bool was = b->shown;
    if (in->warning != b->warning || !in->on_screen) {   /* the waiting starts when the page comes on screen */
        b->warning = in->warning;
        b->since = now_ms;
    }
    if (in->always || in->forced) {
        b->shown = true;
    } else if (!in->on_screen) {
        b->shown = b->shown && in->warning;
    } else if (b->shown != in->warning && now_ms - b->since >= (in->warning ? TOP_BAR_WARN_MS : TOP_BAR_CLEAR_MS)) {
        b->shown = in->warning;
    }
    return b->shown != was;
}
