/* Simulator TLS connection: libcurl's connect-only mode behind hal_tls_t, so the certificate check uses the same
 * Windows store as the HTTP requests. */
#ifndef TLS_SIM_H
#define TLS_SIM_H

#include "hal.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Needs hal_sim_http_init() to have run (it starts libcurl). */
const hal_tls_t *hal_sim_tls(void);

#ifdef __cplusplus
}
#endif
#endif
