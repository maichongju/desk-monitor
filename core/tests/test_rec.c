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

    printf("test_rec: ok\n");
    return 0;
}
