#include <assert.h>
#include <stdio.h>

#include "bedside.h"

int main(void)
{
    constexpr int NIGHT = 22 * 60 + 30;
    constexpr int MORNING = 7 * 60;
    /* across midnight: the first minute is in, the last is out */
    assert(!bedside_hours(NIGHT, MORNING, NIGHT - 1) && bedside_hours(NIGHT, MORNING, NIGHT));
    assert(bedside_hours(NIGHT, MORNING, 23 * 60 + 59) && bedside_hours(NIGHT, MORNING, 0));
    assert(bedside_hours(NIGHT, MORNING, MORNING - 1) && !bedside_hours(NIGHT, MORNING, MORNING));
    /* within one day */
    assert(bedside_hours(60, 300, 60) && bedside_hours(60, 300, 299) && !bedside_hours(60, 300, 300));
    assert(!bedside_hours(60, 300, 59));
    /* no hours, no time */
    assert(!bedside_hours(300, 300, 300) && !bedside_hours(NIGHT, MORNING, -1));

    /* a touch sends it away until the screen was left alone again */
    assert(!bedside_due(true, NIGHT, MORNING, 0, BEDSIDE_IDLE_MS - 1));
    assert(bedside_due(true, NIGHT, MORNING, 0, BEDSIDE_IDLE_MS));
    assert(!bedside_due(false, NIGHT, MORNING, 0, BEDSIDE_IDLE_MS));
    assert(!bedside_due(true, NIGHT, MORNING, 12 * 60, BEDSIDE_IDLE_MS));
    printf("test_bedside: ok\n");
    return 0;
}
