/* The device's web server (board.h): the two pages, their API and the PC agent's WebSocket at /ws, on esp_http_server.
 * It answers to dashboard.local and announces itself as _deskdash._tcp (mDNS). Which path is what and the API itself are core/web_service.h, the same as the simulator's server.
 *
 * The server has a task of its own and touches nothing of the program's. An API request is left for the UI task, which
 * answers it from board_web_poll() while the server task waits. The agent's messages cross the same way: received ones
 * are queued for the UI task, and what the UI task sends is queued for the server task, so the UI never waits on a
 * socket. Bodies and messages are cleared after use: one of them holds the Bambu token. */
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "mdns.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "board.h"
#include "system/pclink.h"
#include "web_service.h"

#define STACK       6144
#define PORT        80
#define SOCKETS     6         /* open at once; the one idle longest makes room */
#define UI_WAIT_MS  3000      /* for the UI task to answer a request */
#define BODY_MS     5000      /* for a whole body to arrive */
#define SLOTS       4         /* agent messages waiting for the UI task */
#define SLOT_MS     1000      /* how long a message waits for a free slot before the link is dropped */
#define SENDS_MAX   8         /* messages to the agent waiting to be sent */
#define ORIGIN_MAX  64

static const char *TAG = "web";

static httpd_handle_t   server;
static SemaphoreHandle_t mutex, answered;
static board_web_cfg_t  cfg;

/* One request at a time: the server task hands the requests over one by one. */
static struct {
    bool        pending;
    const char *method;
    char        path[WEB_PATH_MAX];
    size_t      body_len;
    int         status;
    char        body[WEB_BODY_MAX + 1];
    char        reply[WEB_REPLY_MAX];
} *api;

typedef struct {
    size_t len;
    char   text[PCLINK_MAX_MSG];
} message_t;

/* The agent's link, under `mutex`. */
static struct {
    int       fd;          /* -1: no agent */
    uint32_t  session;
    uint32_t  seen;        /* the session the UI task knows of. Until it has asked, it neither reads nor sends: a new
                            * connection must not get what the one it replaced had proved */
    message_t *slot;       /* SLOTS of them, a ring */
    int       head, count;
} agent = {.fd = -1};
static atomic_int sends;

static void lock(void)
{
    xSemaphoreTake(mutex, portMAX_DELAY);
}

static void unlock(void)
{
    xSemaphoreGive(mutex);
}

/* ---- the pages and the API ---- */

static const char *status_line(int status)
{
    switch (status) {
    case 200: return "200 OK";
    case 400: return "400 Bad Request";
    case 403: return "403 Forbidden";
    case 404: return "404 Not Found";
    case 405: return "405 Method Not Allowed";
    case 413: return "413 Payload Too Large";
    case 414: return "414 URI Too Long";
    case 503: return "503 Service Unavailable";
    default: return "500 Internal Server Error";
    }
}

static esp_err_t send_json(httpd_req_t *req, int status, const char *body)
{
    httpd_resp_set_status(req, status_line(status));
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, body);
}

/* A request refused before its body was read: the connection closes, or the body would be read as the next request. */
static esp_err_t refuse(httpd_req_t *req, int status, const char *code)
{
    char body[64];
    snprintf(body, sizeof body, "{\"error\":\"%s\"}", code);
    httpd_resp_set_hdr(req, "Connection", "close");
    (void)send_json(req, status, body);
    return ESP_FAIL;
}

static esp_err_t send_page(httpd_req_t *req, const unsigned char *page, size_t len)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, (const char *)page, (ssize_t)len);
}

static bool read_body(httpd_req_t *req, char *out, size_t len)
{
    int64_t deadline = esp_timer_get_time() + BODY_MS * 1000LL;
    for (size_t got = 0; got < len;) {
        if (esp_timer_get_time() > deadline) {
            return false;
        }
        int n = httpd_req_recv(req, out + got, len - got);
        if (n > 0) {
            got += (size_t)n;
        } else if (n != HTTPD_SOCK_ERR_TIMEOUT) {
            return false;
        }
    }
    return true;
}

/* Leaves the request for the UI task and waits for its answer. */
static esp_err_t ask_ui(httpd_req_t *req)
{
    if (strlen(req->uri) >= sizeof api->path) {
        return refuse(req, 414, "too_large");
    }
    if (req->content_len > WEB_BODY_MAX) {
        return refuse(req, 413, "too_large");
    }
    size_t len = req->content_len;
    if (!read_body(req, api->body, len)) {   /* the UI task does not look before `pending` */
        memset(api->body, 0, len);
        return ESP_FAIL;
    }
    api->body[len] = '\0';
    api->body_len = len;
    api->method = http_method_str((enum http_method)req->method);
    strcpy(api->path, req->uri);
    (void)xSemaphoreTake(answered, 0);
    lock();
    api->pending = true;
    unlock();
    bool done = xSemaphoreTake(answered, pdMS_TO_TICKS(UI_WAIT_MS)) == pdTRUE;
    if (!done) {
        lock();   /* the UI task answers with the lock held: after this it has, or it never will */
        done = !api->pending;
        api->pending = false;
        unlock();
    }
    esp_err_t err = done ? send_json(req, api->status, api->reply) : send_json(req, 503, "{\"error\":\"busy\"}");
    memset(api->body, 0, len);
    memset(api->reply, 0, sizeof api->reply);
    return err;
}

static esp_err_t request(httpd_req_t *req)
{
    switch (web_service_route(http_method_str((enum http_method)req->method), req->uri)) {
    case WEB_ROUTE_WATCHLIST_PAGE:
        return send_page(req, cfg.watch_page, cfg.watch_page_len);
    case WEB_ROUTE_PRINTER_PAGE:
        return send_page(req, cfg.printer_page, cfg.printer_page_len);
    case WEB_ROUTE_AGENT:   /* /ws has a handler of its own */
    case WEB_ROUTE_API:
        break;
    }
    return ask_ui(req);
}

void board_web_poll(void)
{
    if (server == nullptr) {
        return;
    }
    lock();
    if (api->pending) {
        api->reply[0] = '\0';
        api->status = cfg.api(cfg.ctx, api->method, api->path, api->body, api->body_len, api->reply, sizeof api->reply);
        api->pending = false;
        xSemaphoreGive(answered);
    }
    unlock();
}

/* ---- the agent's WebSocket ---- */

/* Forgets the link to `fd`, when it is the current one. The lock is held. */
static void forget(int fd)
{
    if (agent.fd == fd) {
        agent.fd = -1;
        agent.head = agent.count = 0;
    }
}

static void closed(httpd_handle_t hd, int fd)
{
    (void)hd;
    lock();
    forget(fd);
    unlock();
    close(fd);
}

/* No Origin header (the agent) or the device's own page. Anything else is another web page trying to reach the device
 * through the visitor's browser. */
static esp_err_t before_upgrade(httpd_req_t *req)
{
    char origin[ORIGIN_MAX];
    esp_err_t err = httpd_req_get_hdr_value_str(req, "Origin", origin, sizeof origin);
    if (err == ESP_ERR_NOT_FOUND) {
        return ESP_OK;
    }
    const hal_wifi_t *radio = board_wifi();
    hal_wifi_status_t st;
    radio->status(radio->ctx, &st);
    const char *const own[] = {st.ip[0] != '\0' ? st.ip : nullptr, BOARD_HOST_NAME ".local"};
    if (err == ESP_OK && web_service_origin_ok(origin, strlen(origin), own, 2)) {
        return ESP_OK;
    }
    (void)refuse(req, 403, "forbidden_origin");
    return ESP_FAIL;
}

/* A new connection replaces the old one, since an agent that reconnects after a drop often arrives before the old
 * socket is seen to be dead. */
static esp_err_t upgraded(httpd_req_t *req)
{
    int fd = httpd_req_to_sockfd(req);
    lock();
    int old = agent.fd;
    agent.fd = fd;
    agent.session++;
    agent.head = agent.count = 0;
    unlock();
    if (old >= 0 && old != fd) {
        (void)httpd_sess_trigger_close(server, old);
    }
    return ESP_OK;
}

/* One frame from the agent. Text frames that are whole messages are the protocol; anything else closes the link. */
static esp_err_t agent_frame(httpd_req_t *req)
{
    int fd = httpd_req_to_sockfd(req);
    if (httpd_ws_get_fd_info(server, fd) != HTTPD_WS_CLIENT_WEBSOCKET) {
        return refuse(req, 400, "websocket_expected");
    }
    httpd_ws_frame_t f = {};
    if (httpd_ws_recv_frame(req, &f, 0) != ESP_OK) {
        return ESP_FAIL;
    }
    if (f.type != HTTPD_WS_TYPE_TEXT || !f.final || f.len > PCLINK_MAX_MSG) {
        return ESP_FAIL;
    }
    for (int waited = 0;; waited += 10) {
        lock();
        if (agent.fd != fd) {   /* replaced or closed: nothing of it is wanted */
            unlock();
            return ESP_FAIL;
        }
        if (agent.count < SLOTS) {
            break;   /* with the lock */
        }
        unlock();
        if (waited >= SLOT_MS) {
            return ESP_FAIL;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    message_t *m = &agent.slot[(agent.head + agent.count) % SLOTS];
    unlock();   /* only this task writes a free slot, and the UI task reads none before `count` says so */
    f.payload = (uint8_t *)m->text;
    if (f.len > 0 && httpd_ws_recv_frame(req, &f, f.len) != ESP_OK) {
        return ESP_FAIL;
    }
    lock();
    if (agent.fd == fd && f.len > 0) {
        m->len = f.len;
        agent.count++;
    }
    unlock();
    return ESP_OK;
}

typedef struct {
    int    fd;
    size_t len;       /* 0: close the link */
    char   text[];
} send_t;

/* On the server task. */
static void do_send(void *arg)
{
    send_t *s = arg;
    if (httpd_ws_get_fd_info(server, s->fd) == HTTPD_WS_CLIENT_WEBSOCKET) {
        static uint8_t normal[2] = {0x03, 0xE8};   /* 1000 */
        httpd_ws_frame_t f = {.final = true, .type = s->len > 0 ? HTTPD_WS_TYPE_TEXT : HTTPD_WS_TYPE_CLOSE,
                              .payload = s->len > 0 ? (uint8_t *)s->text : normal, .len = s->len > 0 ? s->len : sizeof normal};
        esp_err_t err = httpd_ws_send_frame_async(server, s->fd, &f);
        if (err != ESP_OK || s->len == 0) {
            (void)httpd_sess_trigger_close(server, s->fd);
        }
    }
    memset(s->text, 0, s->len);   /* a pairing token passes here once */
    heap_caps_free(s);
    atomic_fetch_sub(&sends, 1);
}

static bool queue_send(int fd, const char *text, size_t len)
{
    send_t *s = heap_caps_malloc(sizeof *s + len, MALLOC_CAP_SPIRAM);
    if (s == nullptr) {
        return false;
    }
    s->fd = fd;
    s->len = len;
    if (len > 0) {
        memcpy(s->text, text, len);
    }
    atomic_fetch_add(&sends, 1);
    if (httpd_queue_work(server, do_send, s) != ESP_OK) {
        atomic_fetch_sub(&sends, 1);
        heap_caps_free(s);
        return false;
    }
    return true;
}

static int current_fd(void)
{
    lock();
    int fd = agent.fd;
    unlock();
    return fd;
}

/* The link the UI task knows of; -1 when it is gone or another took its place. */
static int seen_fd(void)
{
    lock();
    int fd = agent.session == agent.seen ? agent.fd : -1;
    unlock();
    return fd;
}

static bool link_connected(void *ctx)
{
    (void)ctx;
    return server != nullptr && current_fd() >= 0;
}

static uint32_t link_session(void *ctx)
{
    (void)ctx;
    if (server == nullptr) {
        return 0;
    }
    lock();
    uint32_t session = agent.seen = agent.session;
    unlock();
    return session;
}

static size_t link_recv(void *ctx, char *buf, size_t cap)
{
    (void)ctx;
    if (server == nullptr) {
        return 0;
    }
    size_t n = 0;
    lock();
    if (agent.count > 0 && agent.session == agent.seen) {
        message_t *m = &agent.slot[agent.head];
        n = m->len > cap ? cap : m->len;   /* cap: too long for the caller, who can tell */
        if (m->len <= cap) {
            memcpy(buf, m->text, n);
        }
        memset(m->text, 0, m->len);
        agent.head = (agent.head + 1) % SLOTS;
        agent.count--;
    }
    unlock();
    return n;
}

static bool link_send(void *ctx, const char *msg, size_t len)
{
    (void)ctx;
    int fd = server != nullptr ? seen_fd() : -1;
    return fd >= 0 && len > 0 && len <= PCLINK_MAX_MSG && atomic_load(&sends) < SENDS_MAX && queue_send(fd, msg, len);
}

static void link_close(void *ctx)
{
    (void)ctx;
    if (server == nullptr) {
        return;
    }
    int fd = seen_fd();
    if (fd < 0) {
        return;
    }
    lock();
    forget(fd);
    unlock();
    if (!queue_send(fd, nullptr, 0)) {
        (void)httpd_sess_trigger_close(server, fd);
    }
}

const hal_pclink_t *board_web_pclink(void)
{
    static const hal_pclink_t LINK = {.connected = link_connected, .recv = link_recv, .send = link_send, .close = link_close,
                                      .session = link_session};
    return &LINK;
}

/* ---- starting ---- */

/* dashboard.local, and the service the PC agent can look for. */
static void announce(void)
{
    esp_err_t err = mdns_init();
    err = err == ESP_OK ? mdns_hostname_set(BOARD_HOST_NAME) : err;
    err = err == ESP_OK ? mdns_instance_name_set("Desk Dashboard") : err;
    err = err == ESP_OK ? mdns_service_add(nullptr, "_deskdash", "_tcp", PORT, nullptr, 0) : err;
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "not announced on the network: %s", esp_err_to_name(err));
    }
}

bool board_web_start(const board_web_cfg_t *config)
{
    cfg = *config;
    mutex = xSemaphoreCreateMutex();
    answered = xSemaphoreCreateBinary();
    api = heap_caps_calloc(1, sizeof *api, MALLOC_CAP_SPIRAM);
    agent.slot = heap_caps_calloc(SLOTS, sizeof *agent.slot, MALLOC_CAP_SPIRAM);
    if (mutex == nullptr || answered == nullptr || api == nullptr || agent.slot == nullptr) {
        return false;
    }
    httpd_config_t hc = HTTPD_DEFAULT_CONFIG();
    hc.stack_size = STACK;
    hc.task_caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    hc.server_port = PORT;
    hc.task_priority = 4;   /* below the screen */
    hc.max_open_sockets = SOCKETS;
    hc.lru_purge_enable = true;
    hc.max_uri_handlers = 8;
    hc.uri_match_fn = httpd_uri_match_wildcard;
    hc.close_fn = closed;
    hc.recv_wait_timeout = 3;
    hc.send_wait_timeout = 3;
    esp_err_t err = httpd_start(&server, &hc);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "the web server did not start: %s", esp_err_to_name(err));
        server = nullptr;
        return false;
    }
    const httpd_uri_t ws = {.uri = "/ws", .method = HTTP_GET, .handler = agent_frame, .is_websocket = true,
                            .ws_pre_handshake_cb = before_upgrade, .ws_post_handshake_cb = upgraded};
    ESP_ERROR_CHECK(httpd_register_uri_handler(server, &ws));
    static const httpd_method_t METHODS[] = {HTTP_GET, HTTP_POST, HTTP_PATCH, HTTP_PUT, HTTP_DELETE};
    for (size_t i = 0; i < sizeof METHODS / sizeof METHODS[0]; i++) {
        const httpd_uri_t any = {.uri = "/*", .method = METHODS[i], .handler = request};
        ESP_ERROR_CHECK(httpd_register_uri_handler(server, &any));
    }
    announce();
    return true;
}
