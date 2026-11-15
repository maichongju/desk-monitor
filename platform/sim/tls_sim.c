#include "tls_sim.h"

#include <curl/curl.h>
#include <stdio.h>

static CURL *conn;

/* Waits until the socket can be read (or written) or `ms` has passed. */
static bool wait_socket(bool for_write, uint32_t ms)
{
    curl_socket_t fd = CURL_SOCKET_BAD;
    if (curl_easy_getinfo(conn, CURLINFO_ACTIVESOCKET, &fd) != CURLE_OK || fd == CURL_SOCKET_BAD) {
        return false;
    }
    fd_set set;
    FD_ZERO(&set);
    FD_SET(fd, &set);
    struct timeval tv = {.tv_sec = (long)(ms / 1000), .tv_usec = (long)(ms % 1000) * 1000};
    int r = select((int)fd + 1, for_write ? nullptr : &set, for_write ? &set : nullptr, nullptr, &tv);
    return r > 0;
}

static void tls_close(void *ctx)
{
    (void)ctx;
    if (conn != nullptr) {
        curl_easy_cleanup(conn);
        conn = nullptr;
    }
}

static bool tls_open(void *ctx, const char *host, uint16_t port, uint32_t timeout_ms)
{
    tls_close(ctx);
    conn = curl_easy_init();
    if (conn == nullptr) {
        return false;
    }
    char url[160];
    snprintf(url, sizeof url, "https://%s:%u/", host, (unsigned)port);
    curl_easy_setopt(conn, CURLOPT_URL, url);
    curl_easy_setopt(conn, CURLOPT_CONNECT_ONLY, 1L);   /* TCP and the TLS handshake, then hands the socket over */
    curl_easy_setopt(conn, CURLOPT_CONNECTTIMEOUT_MS, (long)timeout_ms);
    curl_easy_setopt(conn, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(conn, CURLOPT_SSL_OPTIONS, (long)CURLSSLOPT_NATIVE_CA);
    if (curl_easy_perform(conn) != CURLE_OK) {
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
    for (int attempt = 0; attempt < 2; attempt++) {
        size_t got = 0;
        CURLcode rc = curl_easy_recv(conn, buf, cap, &got);
        if (rc == CURLE_OK) {
            return got > 0 ? (int)got : -1;   /* zero bytes from a readable socket: the peer closed */
        }
        if (rc != CURLE_AGAIN) {
            return -1;
        }
        /* The TLS layer may already hold decrypted bytes the socket does not show, so ask first, then wait. */
        if (attempt == 1 || wait_ms == 0 || !wait_socket(false, wait_ms)) {
            return 0;
        }
    }
    return 0;
}

static bool tls_send(void *ctx, const void *buf, size_t len)
{
    (void)ctx;
    if (conn == nullptr) {
        return false;
    }
    const char *p = buf;
    while (len > 0) {
        size_t sent = 0;
        CURLcode rc = curl_easy_send(conn, p, len, &sent);
        if (rc == CURLE_AGAIN) {
            if (!wait_socket(true, 10'000)) {
                return false;
            }
            continue;
        }
        if (rc != CURLE_OK) {
            return false;
        }
        p += sent;
        len -= sent;
    }
    return true;
}

static const hal_tls_t TLS = {.open = tls_open, .recv = tls_recv, .send = tls_send, .close = tls_close};

const hal_tls_t *hal_sim_tls(void)
{
    return &TLS;
}
