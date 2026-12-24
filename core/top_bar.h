/* When the title bar stands over a page (docs/v2-guide.md, section 2). Always, unless the owner switched it off; then only
 * while the page has a warning to show in it. It comes and goes late, so that a warning that is there for a moment, or
 * gone for one, does not move the page's blocks to and fro. Pure C. */
#ifndef TOP_BAR_H
#define TOP_BAR_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

constexpr uint32_t TOP_BAR_WARN_MS = 5000;    /* a warning this old brings the bar back */
constexpr uint32_t TOP_BAR_CLEAR_MS = 15000;  /* and it stays this long after the warning */

typedef struct {
    bool     shown;
    bool     warning;   /* as last seen */
    uint32_t since;     /* when `warning` last changed */
} top_bar_t;

typedef struct {
    bool always;        /* the "Top bar" switch */
    bool forced;        /* a screen of the page that cannot do without its name */
    bool warning;       /* the page has a warning to show */
    bool on_screen;
} top_bar_in_t;

/* Without any waiting: at the start, and when the switch is changed. */
void top_bar_reset(top_bar_t *b, bool shown, uint32_t now_ms);

/* Returns whether `shown` changed. A page that is not on screen keeps its bar as it was left while its warning lasts, so
 * that it does not move when the page comes back, and loses it when the warning is gone. */
[[nodiscard]] bool top_bar_step(top_bar_t *b, const top_bar_in_t *in, uint32_t now_ms);

#ifdef __cplusplus
}
#endif
#endif
