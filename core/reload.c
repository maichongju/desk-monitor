#include "reload.h"

bool reload_tap(reload_t *r, uint32_t now_ms)
{
    if (r->running) {
        return false;
    }
    r->running = true;
    r->since = now_ms;
    r->fetching = !r->asked_once || now_ms - r->asked >= RELOAD_GAP_MS;
    if (r->fetching) {
        r->asked_once = true;
        r->asked = now_ms;
    }
    return r->fetching;
}

void reload_refused(reload_t *r)
{
    r->fetching = false;
    r->asked_once = false;
}

bool reload_step(reload_t *r, bool done, uint32_t now_ms)
{
    if (r->running) {
        uint32_t waited = now_ms - r->since;
        r->running = r->fetching ? !done && waited < RELOAD_MAX_MS : waited < RELOAD_BRIEF_MS;
    }
    return r->running;
}
