#include "bedside.h"

bool bedside_hours(int from, int to, int minute)
{
    if (minute < 0 || from == to) {
        return false;
    }
    return from < to ? minute >= from && minute < to : minute >= from || minute < to;
}

bool bedside_due(bool on, int from, int to, int minute, uint32_t idle_ms)
{
    return on && bedside_hours(from, to, minute) && idle_ms >= BEDSIDE_IDLE_MS;
}
