/* The location job (Settings > Time & place > Location, Auto): ask an HTTPS IP-lookup service where the
 * network address is, and report that place. The scheduler calls ipgeo_run() and owns the timing and the
 * back-off; the caller triggers it again whenever Wi-Fi joins a different network. A failed run keeps
 * the last place. An IP lookup can be wrong (VPN, ISP address); Manual location is the fix. Pure C; the
 * network comes in through hal_http_t, so tests use a fake. */
#ifndef IPGEO_H
#define IPGEO_H

#include <stddef.h>
#include <stdint.h>

#include "hal.h"
#include "base/net_status.h"
#include "place/place.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ipwho.is: HTTPS, no key, and `fields` keeps the reply near 250 bytes. */
constexpr char IPGEO_URL[] =
    "https://ipwho.is/?fields=success,message,city,region,country,country_code,latitude,longitude";

constexpr size_t   IPGEO_REPLY_MAX = 1024;
constexpr uint32_t IPGEO_FETCH_PERIOD_MS = 24 * 60 * 60'000;   /* the address rarely moves; Wi-Fi joins re-trigger */
constexpr uint32_t IPGEO_HTTP_TIMEOUT_MS = 10'000;

typedef place_info_t ipgeo_result_t;

typedef enum {
    IPGEO_OK = 0,
    IPGEO_BAD_JSON,      /* not JSON, or cut off */
    IPGEO_LOOKUP_FAILED, /* the service answered {"success":false,...} */
    IPGEO_NO_PLACE       /* valid JSON without usable coordinates */
} ipgeo_status_t;

/* Fills `out` from a reply. The name is the city, else the region, else the country. On a failure `out` is
 * zeroed. */
ipgeo_status_t ipgeo_parse(const char *text, size_t len, ipgeo_result_t *out);

/* Called from ipgeo_run() when the found place differs from the last one (and for the first one). */
typedef void (*ipgeo_on_place_t)(void *user, const ipgeo_result_t *found);

typedef struct {
    const hal_http_t *http;
    ipgeo_on_place_t  on_place;
    void             *user;
    ipgeo_result_t    last;
    bool              have_last;
    char              reply[IPGEO_REPLY_MAX];
    size_t            len;
    bool              overflow;
} ipgeo_t;

/* Everything passed in must outlive `g`. `on_place` may be nullptr. */
void ipgeo_init(ipgeo_t *g, const hal_http_t *http, ipgeo_on_place_t on_place, void *user);

/* One run, for sched_spec_t.run_net with `user` = the ipgeo_t. NET_OK when a place was found. `on_place` is called on
 * the worker that runs this, so it must only hand the place over (see the pending place in the simulator's main). */
net_result_t ipgeo_run(void *user);

#ifdef __cplusplus
}
#endif
#endif
