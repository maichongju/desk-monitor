/* Simulator HTTP: libcurl behind hal_http_t. */
#ifndef HTTP_SIM_H
#define HTTP_SIM_H

#include "hal.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Call once before any request and once at exit. */
bool hal_sim_http_init(void);
void hal_sim_http_deinit(void);

/* One handle per request: for one-shot threads (the city search) and anything that runs now and then. */
const hal_http_t *hal_sim_http(void);

/* One handle kept per calling thread, so repeated requests to the same host reuse the open connection instead of
 * paying a new TCP and TLS handshake each time. For the net manager's workers, which live as long as the program. */
const hal_http_t *hal_sim_http_pooled(void);

/* Test aid: while on, every request fails at once as if the network were down. */
void hal_sim_http_set_offline(bool offline);

#ifdef __cplusplus
}
#endif
#endif
