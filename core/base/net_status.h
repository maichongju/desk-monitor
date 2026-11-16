/* The result of a network job run: one status that tells a receiver at a glance whether it worked and, if not, why.
 * The fetch jobs return it, the scheduler (the net manager) backs off by it, and the screens can show the last one
 * of a job (sched_last()). Pure C; the HTTP layer's own result (hal_http_result_t) maps onto it in one place. */
#ifndef NET_STATUS_H
#define NET_STATUS_H

#include <stdint.h>

#include "hal.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum : uint8_t {
    NET_OK = 0,
    NET_NOT_FOUND,       /* 404: a valid "no such thing" (an unknown callsign or symbol), not a failure */
    NET_NO_CONNECTION,   /* no Wi-Fi, DNS or TLS failure */
    NET_TIMEOUT,
    NET_RATE_LIMITED,    /* 429: retry_after_ms says how long to leave the service alone */
    NET_SERVER_ERROR,    /* the server answered, but not with 2xx (and not 404 or 429) */
    NET_BAD_REPLY,       /* arrived but unusable: cut off, too big, or the parser refused it */
    NET_CANCELLED,       /* the run was dropped because its settings changed meanwhile; it runs again at once */
    NET_ERROR_OTHER,     /* anything else; platform_code has the raw error. Never used for a parser's refusal. */
    NET_STATUS_COUNT
} net_status_t;

typedef struct {
    net_status_t status;
    int          http_code;        /* 0 when no reply arrived */
    uint32_t     took_ms;          /* how long the run took; filled in by the scheduler */
    uint32_t     retry_after_ms;   /* only with NET_RATE_LIMITED, 0 when the server did not say */
    int          platform_code;    /* only with NET_ERROR_OTHER (and handy for logs with NET_NO_CONNECTION) */
} net_result_t;

/* A result with just a status. */
[[nodiscard]] net_result_t net_result(net_status_t status);

/* The result of one HTTP request: the one place where the HAL's error classes become net statuses. */
[[nodiscard]] net_result_t net_from_http(hal_http_result_t r);

/* True for NET_OK and NET_NOT_FOUND: the service answered and nothing needs retrying. */
[[nodiscard]] bool net_succeeded(net_result_t r);

/* "ok", "not found", "no connection", ... for logs. */
[[nodiscard]] const char *net_status_name(net_status_t status);

#ifdef __cplusplus
}
#endif
#endif
