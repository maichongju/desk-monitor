/* HTTPS GET on the board (hal.h). It is written on esp-tls rather than esp_http_client so that every wait is short: a
 * request is dropped within a fraction of a second of its `cancelled` hook saying so, and ends at its own deadline. Only
 * the name lookup cannot be interrupted.
 *
 * The server's certificate, its name and its dates are always checked, against ESP-IDF's bundle of root certificates. A request says
 * what it is: User-Agent "SmartDashboard/0.1" unless its own header lines name another. Connections are kept open for
 * a while and used again, so the radar's request every few seconds needs no new handshake. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_tls.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "http_parser.h"
#include "lwip/netdb.h"
#include "lwip/sockets.h"
#include "mbedtls/platform_time.h"
#include "mbedtls/ssl.h"

#include "base/url.h"
#include "board.h"

#define AGENT        "SmartDashboard/0.1"
#define SLICE_MS     100       /* the longest one wait, so the cancel hook is asked often */
#define KEPT         3         /* idle connections */
#define KEPT_MS      45'000    /* servers close an idle one after a minute or so */
#define REQUEST_MAX  2048      /* the request line and headers */
#define CHUNK        2048

static const char *TAG = "http";

typedef struct {
    esp_tls_t *tls;
    char       host[URL_HOST_MAX];
    uint16_t   port;
    int64_t    idle_since;
} conn_t;

static conn_t            kept[KEPT];
static SemaphoreHandle_t kept_mutex;

typedef struct {
    const hal_http_req_t *req;
    hal_http_sink_t       sink;
    void                 *user;
    int64_t               deadline;   /* esp_timer time */
    bool                  complete, refused, got_bytes;
    char                  field[16];
    size_t                field_len;
    bool                  in_value;
    char                  value[16];
    size_t                value_len;
    uint32_t              retry_after_ms;
} request_t;

/* ---- the waits ---- */

static hal_http_err_t stopped(const request_t *r)
{
    if (r->req->cancelled != nullptr && r->req->cancelled(r->req->cancel_arg)) {
        return HAL_HTTP_ERR_CANCELLED;
    }
    return esp_timer_get_time() >= r->deadline ? HAL_HTTP_ERR_TIMEOUT : HAL_HTTP_OK;
}

/* Waits up to a slice for the socket. */
static void wait_for(int fd, bool to_write)
{
    fd_set set;
    FD_ZERO(&set);
    FD_SET(fd, &set);
    struct timeval tv = {.tv_usec = SLICE_MS * 1000};
    (void)select(fd + 1, to_write ? nullptr : &set, to_write ? &set : nullptr, nullptr, &tv);
}

/* ---- the connection ---- */

static void conn_close(esp_tls_t *tls)
{
    if (tls != nullptr) {
        esp_tls_conn_destroy(tls);
    }
}

/* A TCP connection that never blocks for longer than a slice. */
static hal_http_err_t tcp_connect(const request_t *r, const url_parts_t *u, int *out_fd, int *code)
{
    char port[8];
    snprintf(port, sizeof port, "%u", u->port);
    const struct addrinfo hints = {.ai_family = AF_INET, .ai_socktype = SOCK_STREAM};
    struct addrinfo *found = nullptr;
    int rc = getaddrinfo(u->host, port, &hints, &found);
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
            while ((err = stopped(r)) == HAL_HTTP_OK) {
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

static hal_http_err_t conn_open(const request_t *r, const url_parts_t *u, esp_tls_t **out, int *code)
{
    int fd = -1;
    hal_http_err_t err = tcp_connect(r, u, &fd, code);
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
        int done = esp_tls_conn_new_async(u->host, (int)strlen(u->host), u->port, &cfg, tls);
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
            ESP_LOGW(TAG, "secure connection to %s refused (tls -0x%x, certificate 0x%x)", u->host, (unsigned)-mbed,
                     (unsigned)flags);
            *code = mbed;
            err = HAL_HTTP_ERR_NETWORK;
            break;
        }
        if ((err = stopped(r)) != HAL_HTTP_OK) {
            break;
        }
        wait_for(fd, false);
    }
    conn_close(tls);
    return err;
}

static esp_tls_t *take_kept(const url_parts_t *u)
{
    esp_tls_t *found = nullptr, *dead[KEPT] = {};
    int64_t now = esp_timer_get_time();
    xSemaphoreTake(kept_mutex, portMAX_DELAY);
    for (int i = 0; i < KEPT; i++) {
        if (kept[i].tls != nullptr && now - kept[i].idle_since > KEPT_MS * 1000LL) {
            dead[i] = kept[i].tls;
            kept[i].tls = nullptr;
        }
        if (found == nullptr && kept[i].tls != nullptr && kept[i].port == u->port && strcmp(kept[i].host, u->host) == 0) {
            found = kept[i].tls;
            kept[i].tls = nullptr;
        }
    }
    xSemaphoreGive(kept_mutex);
    for (int i = 0; i < KEPT; i++) {
        conn_close(dead[i]);
    }
    return found;
}

static void drop_kept(void)
{
    esp_tls_t *dead[KEPT];
    xSemaphoreTake(kept_mutex, portMAX_DELAY);
    for (int i = 0; i < KEPT; i++) {
        dead[i] = kept[i].tls;
        kept[i].tls = nullptr;
    }
    xSemaphoreGive(kept_mutex);
    for (int i = 0; i < KEPT; i++) {
        conn_close(dead[i]);
    }
}

/* Keeps `tls` for the next request to the same server; the oldest makes room. */
static void keep(const url_parts_t *u, esp_tls_t *tls)
{
    xSemaphoreTake(kept_mutex, portMAX_DELAY);
    int at = 0;
    for (int i = 0; i < KEPT; i++) {
        if (kept[i].tls == nullptr) {
            at = i;
            break;
        }
        if (kept[i].idle_since < kept[at].idle_since) {
            at = i;
        }
    }
    esp_tls_t *old = kept[at].tls;
    kept[at] = (conn_t){.tls = tls, .port = u->port, .idle_since = esp_timer_get_time()};
    memcpy(kept[at].host, u->host, sizeof kept[at].host);
    xSemaphoreGive(kept_mutex);
    conn_close(old);
}

/* ---- the reply ---- */

static void header_done(request_t *r)
{
    if (r->in_value && r->field_len == 11 && strncasecmp(r->field, "Retry-After", 11) == 0) {
        r->retry_after_ms = url_retry_after_ms(r->value, r->value_len);
    }
    if (r->in_value) {
        r->field_len = r->value_len = 0;
        r->in_value = false;
    }
}

static int on_field(http_parser *p, const char *at, size_t len)
{
    request_t *r = p->data;
    header_done(r);
    for (size_t i = 0; i < len; i++, r->field_len++) {   /* a longer name is counted, not kept */
        if (r->field_len < sizeof r->field) {
            r->field[r->field_len] = at[i];
        }
    }
    return 0;
}

static int on_value(http_parser *p, const char *at, size_t len)
{
    request_t *r = p->data;
    r->in_value = true;
    for (size_t i = 0; i < len && r->value_len < sizeof r->value; i++) {
        r->value[r->value_len++] = at[i];
    }
    return 0;
}

static int on_headers(http_parser *p)
{
    header_done(p->data);
    return 0;
}

static int on_body(http_parser *p, const char *at, size_t len)
{
    request_t *r = p->data;
    if (!r->sink(r->user, at, len)) {
        r->refused = true;
        return -1;
    }
    return 0;
}

static int on_done(http_parser *p)
{
    ((request_t *)p->data)->complete = true;
    return 0;
}

static const http_parser_settings PARSER = {.on_header_field = on_field, .on_header_value = on_value,
                                            .on_headers_complete = on_headers, .on_body = on_body,
                                            .on_message_complete = on_done};

/* ---- the request ---- */

static int build_request(char *out, size_t cap, const url_parts_t *u, const char *const *headers)
{
    bool agent = false;
    for (const char *const *h = headers; h != nullptr && *h != nullptr; h++) {
        agent = agent || strncasecmp(*h, "User-Agent:", 11) == 0;
    }
    int n = snprintf(out, cap, "GET %s%s HTTP/1.1\r\nHost: %s\r\n%sAccept-Encoding: identity\r\n", u->path[0] == '/' ? "" : "/",
                     u->path, u->host, agent ? "" : "User-Agent: " AGENT "\r\n");
    for (const char *const *h = headers; n > 0 && (size_t)n < cap && h != nullptr && *h != nullptr; h++) {
        n += snprintf(out + n, cap - (size_t)n, "%s\r\n", *h);
    }
    if (n > 0 && (size_t)n < cap) {
        n += snprintf(out + n, cap - (size_t)n, "\r\n");
    }
    return n > 0 && (size_t)n < cap ? n : -1;
}

/* Sends the request on `tls` and reads the reply. */
static hal_http_err_t exchange(request_t *r, esp_tls_t *tls, const char *text, int len, char *chunk, http_parser *parser,
                               int *code)
{
    int fd = -1;
    if (esp_tls_get_conn_sockfd(tls, &fd) != ESP_OK) {
        return HAL_HTTP_ERR_OTHER;
    }
    hal_http_err_t err;
    for (int sent = 0; sent < len;) {
        ssize_t n = esp_tls_conn_write(tls, text + sent, (size_t)(len - sent));
        if (n > 0) {
            sent += (int)n;
            continue;
        }
        if (n != ESP_TLS_ERR_SSL_WANT_READ && n != ESP_TLS_ERR_SSL_WANT_WRITE) {
            *code = (int)n;
            return HAL_HTTP_ERR_NETWORK;
        }
        if ((err = stopped(r)) != HAL_HTTP_OK) {
            return err;
        }
        wait_for(fd, n == ESP_TLS_ERR_SSL_WANT_WRITE);
    }
    http_parser_init(parser, HTTP_RESPONSE);
    parser->data = r;
    while (!r->complete) {
        if ((err = stopped(r)) != HAL_HTTP_OK) {
            return err;
        }
        if (esp_tls_get_bytes_avail(tls) <= 0) {
            wait_for(fd, false);
        }
        ssize_t n = esp_tls_conn_read(tls, chunk, CHUNK);
        if (n == ESP_TLS_ERR_SSL_WANT_READ || n == ESP_TLS_ERR_SSL_WANT_WRITE) {
            continue;
        }
#ifdef MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET
        if (n == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET) {   /* TLS 1.3 sends them among the data */
            continue;
        }
#endif
        if (n < 0) {
            *code = (int)n;
            return HAL_HTTP_ERR_NETWORK;
        }
        r->got_bytes = r->got_bytes || n > 0;
        size_t used = http_parser_execute(parser, &PARSER, chunk, (size_t)n);   /* 0 bytes: the server closed */
        if (r->refused) {
            return HAL_HTTP_ERR_ABORTED;
        }
        if (HTTP_PARSER_ERRNO(parser) != HPE_OK || used != (size_t)n || (n == 0 && !r->complete)) {
            return HAL_HTTP_ERR_NETWORK;
        }
    }
    return HAL_HTTP_OK;
}

static hal_http_result_t http_get(void *ctx, const hal_http_req_t *req, hal_http_sink_t sink, void *user)
{
    (void)ctx;
    url_parts_t u;
    if (!url_split_https(req->url, &u)) {
        return (hal_http_result_t){.err = HAL_HTTP_ERR_OTHER};
    }
    request_t r = {.req = req, .sink = sink, .user = user,
                   .deadline = esp_timer_get_time() + (int64_t)req->timeout_ms * 1000};
    hal_http_result_t out = {.err = stopped(&r)};
    if (out.err != HAL_HTTP_OK) {
        return out;
    }
    const hal_wifi_t *radio = board_wifi();
    hal_wifi_status_t wifi;
    radio->status(radio->ctx, &wifi);
    if (wifi.state != HAL_WIFI_CONNECTED) {   /* say so at once: no name lookup to wait for */
        drop_kept();   /* none of them outlives the network */
        return (hal_http_result_t){.err = HAL_HTTP_ERR_NETWORK};
    }
    if (board_clock()->unix_s(board_clock()->ctx) <= 0) {   /* without the time no certificate's dates can be checked */
        return (hal_http_result_t){.err = HAL_HTTP_ERR_NETWORK};
    }
    char *text = heap_caps_malloc(REQUEST_MAX + CHUNK + sizeof(http_parser), MALLOC_CAP_SPIRAM);
    if (text == nullptr) {
        return (hal_http_result_t){.err = HAL_HTTP_ERR_OTHER, .platform_code = ESP_ERR_NO_MEM};
    }
    char *chunk = text + REQUEST_MAX;
    http_parser *parser = (http_parser *)(chunk + CHUNK);
    int len = build_request(text, REQUEST_MAX, &u, req->headers);
    esp_tls_t *tls = len > 0 ? take_kept(&u) : nullptr;
    bool reused = tls != nullptr;
    out.err = len > 0 ? HAL_HTTP_OK : HAL_HTTP_ERR_OTHER;
    while (out.err == HAL_HTTP_OK) {
        if (tls == nullptr) {
            out.err = conn_open(&r, &u, &tls, &out.platform_code);
        }
        if (out.err == HAL_HTTP_OK) {
            out.err = exchange(&r, tls, text, len, chunk, parser, &out.platform_code);
        }
        if (out.err == HAL_HTTP_ERR_NETWORK && reused && !r.got_bytes) {   /* the kept one was closed meanwhile */
            conn_close(tls);
            tls = nullptr;
            reused = false;
            out.err = HAL_HTTP_OK;
            out.platform_code = 0;
            continue;
        }
        break;
    }
    if (out.err == HAL_HTTP_OK) {
        out.status = parser->status_code;
        if (out.status < 200 || out.status > 299) {
            out.err = HAL_HTTP_ERR_STATUS;
            out.retry_after_ms = r.retry_after_ms;
        }
    }
    if (r.complete && !r.refused && http_should_keep_alive(parser)) {
        keep(&u, tls);
    } else {
        conn_close(tls);
    }
    heap_caps_free(text);
    return out;
}

/* The time for the certificate check: the network's, whatever the chip's clock was set to by hand. */
static mbedtls_time_t tls_time(mbedtls_time_t *out)
{
    mbedtls_time_t t = (mbedtls_time_t)board_clock()->unix_s(board_clock()->ctx);
    if (out != nullptr) {
        *out = t;
    }
    return t;
}

const hal_http_t *board_http(void)
{
    static const hal_http_t HTTP = {.get = http_get};
    if (kept_mutex == nullptr) {   /* the first call is made before the workers start */
        kept_mutex = xSemaphoreCreateMutex();
        assert(kept_mutex != nullptr);
        mbedtls_platform_set_time(tls_time);
    }
    return &HTTP;
}
