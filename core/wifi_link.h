/* What the radio driver does after a join fails or a connection drops: when to try again, and what hal_wifi_t's status
 * says meanwhile. The driver (platform/esp/) feeds it events and starts the attempts it asks for. Pure C.
 *
 * A first join is tried a few times at once, because a single attempt can fail by chance; then the failure is reported,
 * and tries go on in the background, so a router that is still starting is found later. A refused password is not
 * tried for ever. A connection that drops is joined again at once, and for as long as it takes. */
#ifndef WIFI_LINK_H
#define WIFI_LINK_H

#include <stdint.h>

#include "hal.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    WIFI_LINK_REFUSED,     /* the password was not accepted */
    WIFI_LINK_NOT_FOUND,   /* no network of that name answers */
    WIFI_LINK_LOST         /* anything else */
} wifi_link_cause_t;

typedef struct {
    hal_wifi_state_t state;     /* to report */
    bool             wanted;    /* a network was asked for and not left */
    bool             was_up;    /* it has been connected since it was asked for */
    bool             waiting;   /* the next attempt is due at retry_ms */
    uint8_t          failures;  /* in a row, saturating */
    uint32_t         retry_ms;
} wifi_link_t;

/* A new network is asked for: the caller starts the first attempt now. */
void wifi_link_join(wifi_link_t *l);

/* Left on purpose: nothing more is tried. */
void wifi_link_leave(wifi_link_t *l);

/* The connection is up (an address was given). */
void wifi_link_up(wifi_link_t *l);

/* An attempt failed or the connection dropped. */
void wifi_link_down(wifi_link_t *l, wifi_link_cause_t cause, uint32_t now_ms);

/* True once when the next attempt is due: the caller starts it. */
[[nodiscard]] bool wifi_link_due(wifi_link_t *l, uint32_t now_ms);

#ifdef __cplusplus
}
#endif
#endif
