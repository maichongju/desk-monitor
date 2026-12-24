/* A refresh asked for by hand (the reload icon of a page, docs/v2-guide.md, section 7): how long the icon stays dim,
 * and how often a tap may really fetch. Pure C; ui/reload_icon.c draws it. */
#ifndef RELOAD_H
#define RELOAD_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

constexpr uint32_t RELOAD_GAP_MS = 10'000;    /* one fetch in this long at most; a tap sooner only dims */
constexpr uint32_t RELOAD_MAX_MS = 30'000;    /* dim at most this long when nothing arrives */
constexpr uint32_t RELOAD_BRIEF_MS = 1'000;   /* "for a moment": a tap that fetches nothing */

typedef struct {
    bool     running;    /* the icon is dim and takes no touch */
    bool     fetching;   /* something was asked for, and its end is waited for */
    bool     asked_once;
    uint32_t since;      /* of the tap */
    uint32_t asked;      /* of the last fetch */
} reload_t;

/* A tap. True: fetch now. False: nothing to do (it runs already), or too soon, and then it dims for a moment. */
bool reload_tap(reload_t *r, uint32_t now_ms);

/* The fetch that reload_tap() asked for was not started (the service is left alone after failures): a moment's dim, and
 * it does not count as a fetch. */
void reload_refused(reload_t *r);

/* `done`: the answer or a failure has arrived. Returns whether it still runs. */
bool reload_step(reload_t *r, bool done, uint32_t now_ms);

#ifdef __cplusplus
}
#endif
#endif
