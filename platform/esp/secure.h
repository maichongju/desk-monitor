/* A TLS connection whose every wait is short, for the board's own files: HTTPS (http.c) and the printer link (tls.c).
 * The server's certificate, its name and its dates are always checked, against ESP-IDF's bundle of root
 * certificates and the network's time (board_http() sets that up). */
#ifndef BOARD_SECURE_H
#define BOARD_SECURE_H

#include <stdbool.h>
#include <stdint.h>

#include "esp_tls.h"
#include "hal.h"

typedef struct {
    int64_t deadline_us;            /* esp_timer time */
    bool  (*cancelled)(void *arg);  /* optional: true drops what is being done */
    void   *cancel_arg;
} secure_wait_t;

/* HAL_HTTP_OK while there is time and nobody has cancelled. */
hal_http_err_t secure_stopped(const secure_wait_t *w);
/* Waits up to a slice (100 ms) for the socket. */
void secure_wait(int fd, bool to_write);
/* Connects and finishes the handshake. The socket does not block; the caller ends it with esp_tls_conn_destroy().
 * `*code` gets the raw error. Only the name lookup cannot be interrupted. */
hal_http_err_t secure_connect(const secure_wait_t *w, const char *host, uint16_t port, esp_tls_t **out, int *code);

#endif
