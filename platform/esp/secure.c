/* The board's TLS connections (secure.h). */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>

#include "esp_crt_bundle.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "lwip/netdb.h"
#include "lwip/sockets.h"

#include "secure.h"

#define SLICE_MS 100   /* the longest one wait, so the cancel hook is asked often */

static const char *TAG = "tls";

/* ---- the waits ---- */

hal_http_err_t secure_stopped(const secure_wait_t *w)
{
    if (w->cancelled != nullptr && w->cancelled(w->cancel_arg)) {
        return HAL_HTTP_ERR_CANCELLED;
    }
    return esp_timer_get_time() >= w->deadline_us ? HAL_HTTP_ERR_TIMEOUT : HAL_HTTP_OK;
}

void secure_wait(int fd, bool to_write)
{
    fd_set set;
    FD_ZERO(&set);
    FD_SET(fd, &set);
    struct timeval tv = {.tv_usec = SLICE_MS * 1000};
    (void)select(fd + 1, to_write ? nullptr : &set, to_write ? &set : nullptr, nullptr, &tv);
}

/* A TCP connection that never blocks for longer than a slice. */
static hal_http_err_t tcp_connect(const secure_wait_t *w, const char *host, uint16_t number, int *out_fd, int *code)
{
    char port[8];
    snprintf(port, sizeof port, "%u", number);
    const struct addrinfo hints = {.ai_family = AF_INET, .ai_socktype = SOCK_STREAM};
    struct addrinfo *found = nullptr;
    int rc = getaddrinfo(host, port, &hints, &found);
    if (rc != 0 || found == nullptr) {
        *code = rc;
        return HAL_HTTP_ERR_NETWORK;
    }
    int fd = socket(found->ai_family, found->ai_socktype, found->ai_protocol);
    hal_http_err_t err = HAL_HTTP_ERR_NETWORK;
    if (fd < 0) {
        err = HAL_HTTP_ERR_OTHER;
        *code = errno;
    } else {
        fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
        if (connect(fd, found->ai_addr, found->ai_addrlen) == 0) {
            err = HAL_HTTP_OK;
        } else if (errno != EINPROGRESS) {
            *code = errno;
        } else {
            while ((err = secure_stopped(w)) == HAL_HTTP_OK) {
                fd_set set;
                FD_ZERO(&set);
                FD_SET(fd, &set);
                struct timeval tv = {.tv_usec = SLICE_MS * 1000};
                if (select(fd + 1, nullptr, &set, nullptr, &tv) > 0) {
                    int       failed = 0;
                    socklen_t len = sizeof failed;
                    if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &failed, &len) != 0 || failed != 0) {
                        err = HAL_HTTP_ERR_NETWORK;
                        *code = failed;
                    }
                    break;
                }
            }
        }
    }
    freeaddrinfo(found);
    if (err != HAL_HTTP_OK && fd >= 0) {
        close(fd);
        fd = -1;
    }
    *out_fd = fd;
    return err;
}

hal_http_err_t secure_connect(const secure_wait_t *w, const char *host, uint16_t port, esp_tls_t **out, int *code)
{
    int fd = -1;
    hal_http_err_t err = tcp_connect(w, host, port, &fd, code);
    if (err != HAL_HTTP_OK) {
        return err;
    }
    esp_tls_t *tls = esp_tls_init();
    if (tls == nullptr) {
        close(fd);
        return HAL_HTTP_ERR_OTHER;
    }
    /* The socket is connected already, so esp-tls starts from there; from here on it closes it. Neither call can
     * fail with these arguments. */
    (void)esp_tls_set_conn_sockfd(tls, fd);
    (void)esp_tls_set_conn_state(tls, ESP_TLS_CONNECTING);
    /* Not non_block: esp-tls would then wait on the socket itself. The socket does not block, so each call takes the
     * handshake as far as it can and returns. */
    const esp_tls_cfg_t cfg = {.crt_bundle_attach = esp_crt_bundle_attach};
    while (true) {
        int done = esp_tls_conn_new_async(host, (int)strlen(host), port, &cfg, tls);
        if (done == 1) {
            *out = tls;
            return HAL_HTTP_OK;
        }
        if (done < 0) {
            esp_tls_error_handle_t e = nullptr;
            int flags = 0, mbed = 0;
            if (esp_tls_get_error_handle(tls, &e) == ESP_OK) {
                (void)esp_tls_get_and_clear_last_error(e, &mbed, &flags);
            }
            ESP_LOGW(TAG, "secure connection to %s refused (tls -0x%x, certificate 0x%x)", host, (unsigned)-mbed,
                     (unsigned)flags);
            *code = mbed;
            err = HAL_HTTP_ERR_NETWORK;
            break;
        }
        if ((err = secure_stopped(w)) != HAL_HTTP_OK) {
            break;
        }
        secure_wait(fd, false);
    }
    esp_tls_conn_destroy(tls);
    return err;
}
