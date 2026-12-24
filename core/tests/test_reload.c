/* A refresh by hand: one fetch in ten seconds at most, and a dim icon that always comes back. */
#include <assert.h>
#include <stdio.h>

#include "reload.h"

int main(void)
{
    reload_t r = {};
    assert(!reload_step(&r, false, 0));

    /* The first tap fetches, at any time of the clock. A second while it runs does nothing. */
    assert(reload_tap(&r, 100));
    assert(!reload_tap(&r, 200) && r.running);
    assert(reload_step(&r, false, 5'000));
    assert(!reload_step(&r, true, 6'000));   /* the answer */

    /* Sooner than ten seconds after a fetch: a moment's dim, whatever the answer says. */
    assert(!reload_tap(&r, 100 + RELOAD_GAP_MS - 1) && r.running);
    assert(reload_step(&r, true, r.since + RELOAD_BRIEF_MS - 1));
    assert(!reload_step(&r, false, r.since + RELOAD_BRIEF_MS));
    /* That tap did not count: ten seconds after the fetch the next one fetches. */
    assert(reload_tap(&r, 100 + RELOAD_GAP_MS + 2'000));

    /* Nothing arrives: thirty seconds at most. */
    assert(reload_step(&r, false, r.since + RELOAD_MAX_MS - 1));
    assert(!reload_step(&r, false, r.since + RELOAD_MAX_MS));

    /* A fetch that was not started: a moment's dim, and the next tap may fetch at once. */
    uint32_t now = 100'000;
    assert(reload_tap(&r, now));
    reload_refused(&r);
    assert(reload_step(&r, true, now + 10));
    assert(!reload_step(&r, false, now + RELOAD_BRIEF_MS));
    assert(reload_tap(&r, now + RELOAD_BRIEF_MS + 1));

    /* Across the wrap of the clock. */
    reload_t w = {};
    assert(reload_tap(&w, UINT32_MAX - 1'000));
    assert(reload_step(&w, false, 1'000));
    assert(!reload_step(&w, true, 1'500));
    assert(!reload_tap(&w, 2'000));

    puts("PASS");
    return 0;
}
