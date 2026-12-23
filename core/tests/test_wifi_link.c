/* When the radio tries again after a failed join or a drop, and what it says meanwhile. */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>

#include "wifi_link.h"

/* Lets time pass until the next attempt and returns the milliseconds it took. */
static uint32_t wait(wifi_link_t *l, uint32_t *now)
{
    uint32_t from = *now;
    while (!wifi_link_due(l, *now)) {
        assert(*now - from < 120'000);
        *now += 100;
    }
    assert(!wifi_link_due(l, *now));   /* once */
    return *now - from;
}

int main(void)
{
    wifi_link_t l = {};
    uint32_t    now = 0xFFFF'F000u;   /* across the wrap of the clock */

    /* Nothing asked for: events do nothing. */
    wifi_link_down(&l, WIFI_LINK_LOST, now);
    wifi_link_up(&l);
    assert(l.state == HAL_WIFI_DISCONNECTED && !wifi_link_due(&l, now + 100'000));

    /* A wrong password: tried twice, then reported, tried a few more times a minute apart, then left alone. */
    wifi_link_join(&l);
    assert(l.state == HAL_WIFI_CONNECTING);
    wifi_link_down(&l, WIFI_LINK_REFUSED, now);
    assert(l.state == HAL_WIFI_CONNECTING && wait(&l, &now) == 1'000);
    wifi_link_down(&l, WIFI_LINK_REFUSED, now);
    assert(l.state == HAL_WIFI_FAILED_AUTH);
    for (int i = 0; i < 5; i++) {
        assert(wait(&l, &now) == 60'000 && l.state == HAL_WIFI_FAILED_AUTH);
        wifi_link_down(&l, WIFI_LINK_REFUSED, now);
    }
    assert(!l.waiting && !wifi_link_due(&l, now + 3'600'000) && l.state == HAL_WIFI_FAILED_AUTH);

    /* A network that is not there: two tries, then reported, and looked for at a slower and slower pace, for ever. */
    wifi_link_join(&l);
    for (int i = 0; i < 1; i++) {
        wifi_link_down(&l, WIFI_LINK_NOT_FOUND, now);
        assert(l.state == HAL_WIFI_CONNECTING && wait(&l, &now) == 1'000);
    }
    static const uint32_t PACE[] = {10'000, 30'000, 60'000, 60'000, 60'000};
    for (int i = 0; i < 5; i++) {
        wifi_link_down(&l, WIFI_LINK_NOT_FOUND, now);
        assert(l.state == HAL_WIFI_FAILED_NOT_FOUND && wait(&l, &now) == PACE[i]);
    }
    for (int i = 0; i < 300; i++) {   /* the count does not wrap */
        wifi_link_down(&l, WIFI_LINK_NOT_FOUND, now);
    }
    assert(l.waiting && wait(&l, &now) == 60'000);
    wifi_link_up(&l);   /* the router came up at last */
    assert(l.state == HAL_WIFI_CONNECTED && l.was_up && !l.waiting);

    /* A drop: joined again at once, reported only when that keeps failing, never given up. */
    wifi_link_down(&l, WIFI_LINK_LOST, now);
    assert(l.state == HAL_WIFI_CONNECTING && wait(&l, &now) == 1'000);
    wifi_link_down(&l, WIFI_LINK_NOT_FOUND, now);
    assert(l.state == HAL_WIFI_CONNECTING && wait(&l, &now) == 1'000);
    wifi_link_down(&l, WIFI_LINK_NOT_FOUND, now);
    assert(wait(&l, &now) == 1'000);
    wifi_link_down(&l, WIFI_LINK_NOT_FOUND, now);
    assert(l.state == HAL_WIFI_FAILED_NOT_FOUND && wait(&l, &now) == 10'000);
    wifi_link_up(&l);
    /* Refused after it worked (a handshake that timed out): not given up. */
    wifi_link_down(&l, WIFI_LINK_REFUSED, now);
    for (int i = 0; i < 20; i++) {
        (void)wait(&l, &now);
        wifi_link_down(&l, WIFI_LINK_REFUSED, now);
    }
    assert(l.waiting && l.state == HAL_WIFI_FAILED_AUTH);

    /* Leaving ends it. */
    wifi_link_leave(&l);
    assert(l.state == HAL_WIFI_DISCONNECTED && !wifi_link_due(&l, now + 3'600'000));
    wifi_link_down(&l, WIFI_LINK_LOST, now);
    assert(l.state == HAL_WIFI_DISCONNECTED && !l.waiting);

    printf("wifi_link: ok\n");
    return 0;
}
