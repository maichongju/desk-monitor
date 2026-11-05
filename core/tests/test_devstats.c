#include <assert.h>
#include <stdio.h>

#include "system/devstats.h"

int main(void)
{
    store_t s;
    static dev_rec_t body;
    store_init(&s, nullptr);
    assert(store_bind(&s, STORE_DEV, &body, sizeof body, 3'000));

    static devstats_t d;
    devstats_init(&d, &s, 1000);
    static dev_rec_t out;

    /* Nothing is published before a second has passed. */
    devstats_frame(&d, 4000);
    devstats_tick(&d, 1500);
    assert(!store_read(&s, STORE_DEV, &out, sizeof out, 1500, nullptr));

    /* A second closes: fps, average and worst frame, heap and uptime. */
    devstats_frame(&d, 8000);
    devstats_heap(&d, 500'000);
    devstats_heap(&d, 300'000);
    devstats_heap(&d, 400'000);
    devstats_tick(&d, 2000);
    assert(store_read(&s, STORE_DEV, &out, sizeof out, 2000, nullptr));
    assert(out.fps == 2 && out.frame_avg_us == 6000 && out.frame_max_us == 8000);
    assert(out.heap_free == 400'000 && out.heap_min == 300'000);
    assert(out.uptime_s == 1 && out.count == 1 && out.fps_hist[0] == 2);

    /* The counters restart; an idle second reports 0 frames, not the old numbers. */
    devstats_tick(&d, 3000);
    assert(store_read(&s, STORE_DEV, &out, sizeof out, 3000, nullptr));
    assert(out.fps == 0 && out.frame_avg_us == 0 && out.frame_max_us == 0 && out.count == 2);
    assert(out.heap_min == 300'000);

    /* Several ticks inside one second publish once. */
    store_info_t info;
    assert(store_info(&s, STORE_DEV, 3000, &info));
    uint16_t version = info.version;
    devstats_tick(&d, 3200);
    devstats_tick(&d, 3900);
    assert(store_info(&s, STORE_DEV, 3900, &info) && info.version == version);

    /* The history keeps the last minute, oldest first. */
    for (uint32_t t = 4000; t < 4000 + 70 * 1000; t += 1000) {
        devstats_frame(&d, 1000);
        devstats_tick(&d, t);
    }
    assert(store_read(&s, STORE_DEV, &out, sizeof out, 74000, nullptr));
    assert(out.count == DEV_HISTORY_LEN);
    assert(out.fps_hist[DEV_HISTORY_LEN - 1] == 1);

    /* A long stall publishes once, not a burst. */
    assert(store_info(&s, STORE_DEV, 74000, &info));
    version = info.version;
    devstats_tick(&d, 200'000);
    assert(store_info(&s, STORE_DEV, 200'000, &info) && info.version == (uint16_t)(version + 1));
    devstats_tick(&d, 200'100);
    assert(store_info(&s, STORE_DEV, 200'100, &info) && info.version == (uint16_t)(version + 1));

    puts("test_devstats: ok");
    return 0;
}
