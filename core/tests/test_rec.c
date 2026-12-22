#include <assert.h>
#include <stdio.h>

#include "base/rec.h"

int main(void)
{
    rec_hdr_t h;
    rec_init(&h, 1000);

    /* Never received is offline, whatever the clock says. */
    assert(rec_freshness(&h, 0) == REC_OFFLINE);
    assert(rec_freshness(&h, 99999) == REC_OFFLINE);

    rec_publish(&h, 5000);
    assert(h.received && h.version == 1);
    assert(rec_freshness(&h, 5000) == REC_FRESH);
    assert(rec_freshness(&h, 5999) == REC_FRESH);
    assert(rec_freshness(&h, 6000) == REC_STALE);
    assert(rec_freshness(&h, 8000) == REC_STALE);
    assert(rec_freshness(&h, 8001) == REC_OFFLINE);

    rec_publish(&h, 9000);
    assert(h.version == 2);
    assert(rec_freshness(&h, 9000) == REC_FRESH);

    /* Clock wrap. */
    rec_publish(&h, 0xFFFFFF00u);
    assert(rec_freshness(&h, 0x80u) == REC_FRESH);
    assert(rec_freshness(&h, 0xFFFFFF00u + 1500u) == REC_STALE);

    /* A record with no interval is never fresh. */
    rec_init(&h, 0);
    rec_publish(&h, 100);
    assert(rec_freshness(&h, 100) == REC_OFFLINE);

    /* A feed whose job is paused never warns, however old its data gets. */
    rec_watch_t w = {};
    assert(!rec_watch_counts(&w, 100'000));
    /* Resumed: the old data gets one fetch's time, then it counts. */
    rec_watch_set(&w, true, 100'000);
    assert(!rec_watch_counts(&w, 100'000 + REC_WATCH_GRACE_MS - 1));
    rec_watch_set(&w, true, 100'000 + REC_WATCH_GRACE_MS - 1);   /* staying resumed does not restart the wait */
    assert(rec_watch_counts(&w, 100'000 + REC_WATCH_GRACE_MS));
    assert(rec_watch_counts(&w, 100'000u + 0xF0000000u) && rec_watch_counts(&w, 100'001u));   /* and stays so past a wrap */
    rec_watch_set(&w, false, 200'000);
    assert(!rec_watch_counts(&w, 300'000));
    rec_watch_set(&w, true, 300'000);
    assert(!rec_watch_counts(&w, 300'001));

    printf("test_rec: ok\n");
    return 0;
}
