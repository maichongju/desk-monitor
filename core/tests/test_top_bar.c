#include <assert.h>
#include <stdio.h>

#include "top_bar.h"

static bool step(top_bar_t *b, bool always, bool warning, bool on_screen, uint32_t now)
{
    (void)!top_bar_step(b, &(top_bar_in_t){.always = always, .warning = warning, .on_screen = on_screen}, now);
    return b->shown;
}

int main(void)
{
    top_bar_t b;

    /* with the switch on it is always there */
    top_bar_reset(&b, true, 0);
    assert(step(&b, true, false, true, 100'000));
    assert(step(&b, true, false, false, 200'000));

    /* off: a warning brings it back after a moment, not at once */
    top_bar_reset(&b, false, 0);
    assert(!step(&b, false, true, true, 1000));
    assert(!step(&b, false, true, true, 1000 + TOP_BAR_WARN_MS - 1));
    assert(step(&b, false, true, true, 1000 + TOP_BAR_WARN_MS));

    /* and it goes well after the warning; a warning that comes back in between keeps it */
    assert(step(&b, false, false, true, 20'000));
    assert(step(&b, false, true, true, 20'000 + TOP_BAR_CLEAR_MS - 1));
    assert(step(&b, false, false, true, 40'000));
    assert(step(&b, false, false, true, 40'000 + TOP_BAR_CLEAR_MS - 1));
    assert(!step(&b, false, false, true, 40'000 + TOP_BAR_CLEAR_MS));

    /* a warning that lasts a moment does nothing */
    assert(!step(&b, false, true, true, 60'000));
    assert(!step(&b, false, false, true, 61'000));
    assert(!step(&b, false, false, true, 90'000));

    /* away from the screen: nothing comes, the waiting starts on arrival */
    top_bar_reset(&b, false, 0);
    assert(!step(&b, false, true, false, 100'000));
    assert(!step(&b, false, true, false, 200'000));
    assert(!step(&b, false, true, true, 201'000));
    assert(step(&b, false, true, true, 200'000 + TOP_BAR_WARN_MS));
    /* it stays as it was left while the warning lasts, and goes with it */
    assert(step(&b, false, true, false, 300'000));
    assert(!step(&b, false, false, false, 301'000));

    /* a screen that needs its name gets it at once */
    top_bar_reset(&b, false, 0);
    assert(top_bar_step(&b, &(top_bar_in_t){.forced = true}, 10) && b.shown);

    /* the switch turned off: what has a warning keeps the bar */
    top_bar_reset(&b, true, 5);
    assert(step(&b, false, true, true, 6));
    top_bar_reset(&b, false, 5);
    assert(!b.shown);

    printf("top_bar: ok\n");
    return 0;
}
