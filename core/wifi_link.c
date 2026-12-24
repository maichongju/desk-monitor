#include "wifi_link.h"

/* Attempts in a row before a first join is called failed, and before a dropped connection is. */
constexpr unsigned QUICK_TRIES = 3;
constexpr unsigned REFUSED_TRIES = 2;       /* a first join with a refused password */
constexpr unsigned NOT_FOUND_TRIES = 2;     /* a first join of a network not seen: each try already takes a full scan */
constexpr unsigned REFUSED_GIVE_UP = 7;     /* in all, then a refused password is left alone */
constexpr uint32_t QUICK_MS = 1'000;
constexpr uint32_t SLOW_MS[] = {10'000, 30'000, 60'000};
constexpr uint32_t REFUSED_MS = 60'000;

void wifi_link_join(wifi_link_t *l)
{
    *l = (wifi_link_t){.state = HAL_WIFI_CONNECTING, .wanted = true};
}

void wifi_link_leave(wifi_link_t *l)
{
    *l = (wifi_link_t){.state = HAL_WIFI_DISCONNECTED};
}

void wifi_link_up(wifi_link_t *l)
{
    if (!l->wanted) {
        return;
    }
    l->state = HAL_WIFI_CONNECTED;
    l->was_up = true;
    l->waiting = false;
    l->failures = 0;
}

void wifi_link_down(wifi_link_t *l, wifi_link_cause_t cause, uint32_t now_ms)
{
    if (!l->wanted) {
        return;
    }
    if (l->state == HAL_WIFI_CONNECTED) {   /* it dropped: again at once, whatever the reason says */
        l->state = HAL_WIFI_CONNECTING;
        l->failures = 0;
        l->waiting = true;
        l->retry_ms = now_ms + QUICK_MS;
        return;
    }
    if (l->failures < UINT8_MAX) {
        l->failures++;
    }
    bool refused = cause == WIFI_LINK_REFUSED && !l->was_up;
    unsigned quick = refused                                        ? REFUSED_TRIES
                     : cause == WIFI_LINK_NOT_FOUND && !l->was_up ? NOT_FOUND_TRIES
                                                                  : QUICK_TRIES;
    l->waiting = true;
    if (l->failures < quick) {
        l->retry_ms = now_ms + QUICK_MS;
        return;
    }
    l->state = cause == WIFI_LINK_REFUSED   ? HAL_WIFI_FAILED_AUTH
             : cause == WIFI_LINK_NOT_FOUND ? HAL_WIFI_FAILED_NOT_FOUND
                                            : HAL_WIFI_DISCONNECTED;
    if (refused) {
        l->waiting = l->failures < REFUSED_GIVE_UP;
        l->retry_ms = now_ms + REFUSED_MS;
        return;
    }
    unsigned step = l->failures - quick;
    unsigned last = sizeof SLOW_MS / sizeof SLOW_MS[0] - 1;
    l->retry_ms = now_ms + SLOW_MS[step < last ? step : last];
}

bool wifi_link_due(wifi_link_t *l, uint32_t now_ms)
{
    if (!l->wanted || !l->waiting || (int32_t)(now_ms - l->retry_ms) < 0) {
        return false;
    }
    l->waiting = false;
    return true;
}
