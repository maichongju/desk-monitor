#include "screen_power.h"

#include "bedside.h"

/* How far back `since_ms` may lie: far enough for any sleep time, near enough to survive the wrap of the clock. */
constexpr uint32_t LONG_AGO_MS = 1u << 30;

void screen_power_init(screen_power_t *p, uint32_t now_ms)
{
    *p = (screen_power_t){.show = SCREEN_PAGES, .since_ms = now_ms};
}

void screen_power_set(screen_power_t *p, screen_show_t show, uint32_t now_ms)
{
    p->show = show;
    p->by = SCREEN_OFF_BY_HAND;
    p->since_ms = now_ms;
    p->clock_by_hand = show == SCREEN_CLOCK;
}

void screen_power_touch(screen_power_t *p, uint32_t now_ms)
{
    p->show = SCREEN_PAGES;
    p->since_ms = now_ms;
    p->clock_by_hand = false;
}

/* The bedside clock comes by itself: its setting and hours end it again. */
static void clock_comes(screen_power_t *p)
{
    p->show = SCREEN_CLOCK;
    p->clock_by_hand = false;
}

screen_show_t screen_power_run(screen_power_t *p, const screen_power_in_t *in, uint32_t now_ms)
{
    bool hold = in->focus || in->code;
    bool night = in->night_on && bedside_hours(in->night_from, in->night_to, in->minute);
    bool clock_hours = in->clock_on && bedside_hours(in->clock_from, in->clock_to, in->minute);
    /* The untouched time starts again when what kept the screen on is over, and when the bedside clock's hours end. */
    if ((p->held && !hold) || (p->clock_hours && !clock_hours)) {
        p->since_ms = now_ms;
    }
    p->held = hold;
    p->clock_hours = clock_hours;
    if (now_ms - p->since_ms > LONG_AGO_MS) {
        p->since_ms = now_ms - LONG_AGO_MS;
    }
    uint32_t since = now_ms - p->since_ms;
    uint32_t idle = in->idle_ms < since ? in->idle_ms : since;
    bool clock_may = clock_hours && !in->busy && !hold;
    bool night_due = night && !hold && in->idle_ms >= SCREEN_NIGHT_IDLE_MS;

    switch (p->show) {
    case SCREEN_OFF:
        if (p->by == SCREEN_OFF_BY_NIGHT) {
            /* Without a known time the hours are not over, unless the setting was turned off meanwhile. */
            if (!night && (in->minute >= 0 || !in->night_on)) {
                if (clock_may && in->idle_ms >= BEDSIDE_IDLE_MS) {
                    clock_comes(p);
                } else {
                    p->show = SCREEN_PAGES;
                }
                p->since_ms = now_ms;
            }
        } else if (p->by == SCREEN_OFF_BY_IDLE && clock_may && !night && in->idle_ms >= BEDSIDE_IDLE_MS) {
            clock_comes(p);
        }
        break;
    case SCREEN_CLOCK:
        if (night_due) {
            p->show = SCREEN_OFF;
            p->by = SCREEN_OFF_BY_NIGHT;
        } else if (!p->clock_by_hand && (!in->clock_on || (in->minute >= 0 && !clock_hours))) {
            p->show = SCREEN_PAGES;
            p->since_ms = now_ms;
        }
        break;
    case SCREEN_PAGES:
        if (hold) {
            break;
        }
        if (night_due) {
            p->show = SCREEN_OFF;
            p->by = SCREEN_OFF_BY_NIGHT;
        } else if (clock_may) {
            if (bedside_due(in->clock_on, in->clock_from, in->clock_to, in->minute, in->idle_ms)) {
                clock_comes(p);
            }
        } else if (in->sleep_s > 0 && idle >= (uint32_t)in->sleep_s * 1000) {
            p->show = SCREEN_OFF;
            p->by = SCREEN_OFF_BY_IDLE;
        }
        break;
    }
    return p->show;
}
