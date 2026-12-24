/* hal_tls_t on the board (board.h): the one connection of the printer link, over secure.c. */
#include <unistd.h>

#include "esp_timer.h"
#include "esp_tls.h"
#include "lwip/sockets.h"
#include "mbedtls/ssl.h"

#include "board.h"
#include "secure.h"

#define SEND_MS 10'000

static esp_tls_t *conn;
static int        sock = -1;

static void tls_close(void *ctx)
{
    (void)ctx;
    if (conn != nullptr) {
        esp_tls_conn_destroy(conn);
        conn = nullptr;
        sock = -1;
    }
}

static bool tls_open(void *ctx, const char *host, uint16_t port, uint32_t timeout_ms)
{
    tls_close(ctx);
    const hal_wifi_t *radio = board_wifi();
    hal_wifi_status_t st;
    radio->status(radio->ctx, &st);
    /* without the time no certificate's dates can be checked */
    if (st.state != HAL_WIFI_CONNECTED || board_clock()->unix_s(board_clock()->ctx) <= 0) {
        return false;
    }
    secure_wait_t wait = {.deadline_us = esp_timer_get_time() + (int64_t)timeout_ms * 1000};
    int code = 0;
    if (secure_connect(&wait, host, port, &conn, &code) != HAL_HTTP_OK) {
        conn = nullptr;
        return false;
    }
    if (esp_tls_get_conn_sockfd(conn, &sock) != ESP_OK) {
        tls_close(ctx);
        return false;
    }
    return true;
}

static int tls_recv(void *ctx, void *buf, size_t cap, uint32_t wait_ms)
{
    (void)ctx;
    if (conn == nullptr) {
        return -1;
    }
    if (esp_tls_get_bytes_avail(conn) <= 0) {   /* nothing decrypted waits: is there anything on the socket? */
        fd_set set;
        FD_ZERO(&set);
        FD_SET(sock, &set);
        struct timeval tv = {.tv_sec = wait_ms / 1000, .tv_usec = (wait_ms % 1000) * 1000};
        if (select(sock + 1, &set, nullptr, nullptr, &tv) <= 0) {
            return 0;
        }
    }
    ssize_t n = esp_tls_conn_read(conn, buf, cap);
    if (n == ESP_TLS_ERR_SSL_WANT_READ || n == ESP_TLS_ERR_SSL_WANT_WRITE) {
        return 0;
    }
#ifdef MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET
    if (n == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET) {
        return 0;
    }
#endif
    return n > 0 ? (int)n : -1;
}

static bool tls_send(void *ctx, const void *buf, size_t len)
{
    (void)ctx;
    if (conn == nullptr) {
        return false;
    }
    secure_wait_t wait = {.deadline_us = esp_timer_get_time() + SEND_MS * 1000LL};
    const char *p = buf;
    while (len > 0) {
        ssize_t n = esp_tls_conn_write(conn, p, len);
        if (n > 0) {
            p += n;
            len -= (size_t)n;
            continue;
        }
        if ((n != ESP_TLS_ERR_SSL_WANT_READ && n != ESP_TLS_ERR_SSL_WANT_WRITE) || secure_stopped(&wait) != HAL_HTTP_OK) {
            return false;
        }
        secure_wait(sock, n == ESP_TLS_ERR_SSL_WANT_WRITE);
    }
    return true;
}

const hal_tls_t *board_tls(void)
{
    static const hal_tls_t TLS = {.open = tls_open, .recv = tls_recv, .send = tls_send, .close = tls_close};
    (void)board_http();   /* sets the time the certificate check uses */
    return &TLS;
}
