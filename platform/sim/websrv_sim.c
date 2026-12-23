#include "websrv_sim.h"

#include "web_service.h"
#include "ws_proto.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#define SOCK_T SOCKET
#define SOCK_BLOCKED() (WSAGetLastError() == WSAEWOULDBLOCK)
#define strncasecmp _strnicmp
#define SOCK_CLOSE(s) closesocket((SOCK_T)(s))
#else
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#include <strings.h>
#define SOCK_T int
#define SOCK_BLOCKED() (errno == EWOULDBLOCK || errno == EAGAIN)
#define SOCK_CLOSE(s) close((SOCK_T)(s))
#endif

static bool set_nonblocking(intptr_t s)
{
#ifdef _WIN32
    u_long on = 1;
    return ioctlsocket((SOCK_T)s, FIONBIO, &on) == 0;
#else
    int f = fcntl((SOCK_T)s, F_GETFL, 0);
    return f >= 0 && fcntl((SOCK_T)s, F_SETFL, f | O_NONBLOCK) == 0;
#endif
}

static bool ws_connected(void *ctx);
static size_t ws_recv(void *ctx, char *buf, size_t cap);
static bool ws_send_msg(void *ctx, const char *msg, size_t len);
static void ws_close_link(void *ctx);
static uint32_t ws_session(void *ctx);

void websrv_add_page(websrv_t *w, const char *page, size_t page_len)
{
    w->extra_page = page;
    w->extra_len = page_len;
}

bool websrv_open(websrv_t *w, uint16_t port, const char *page, size_t page_len, websrv_handler_t handler, void *ctx)
{
    memset(w, 0, sizeof *w);
    w->listener = -1;
    for (int i = 0; i < WEBSRV_MAX_CONNS; i++) {
        w->conns[i].sock = -1;
    }
    w->page = page;
    w->page_len = page_len;
    w->handler = handler;
    w->ctx = ctx;
    w->port = port;
    w->ws.sock = -1;
    w->pclink = (hal_pclink_t){.ctx = w, .connected = ws_connected, .recv = ws_recv, .send = ws_send_msg, .close = ws_close_link,
                              .session = ws_session};
#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        return false;
    }
#endif
    intptr_t s = (intptr_t)socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) {
        return false;
    }
    struct sockaddr_in addr = {.sin_family = AF_INET, .sin_port = htons(port)};
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind((SOCK_T)s, (struct sockaddr *)&addr, sizeof addr) != 0 ||
        listen((SOCK_T)s, 4) != 0 ||
        !set_nonblocking(s)) {
        SOCK_CLOSE(s);
        return false;
    }
    w->listener = s;
    return true;
}

static void drop(websrv_conn_t *c)
{
    if (c->sock >= 0) {
        SOCK_CLOSE(c->sock);
    }
    c->sock = -1;
    c->in_len = 0;
    c->replying = false;
}

static const char *status_text(int status)
{
    switch (status) {
    case 200: return "OK";
    case 400: return "Bad Request";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 413: return "Payload Too Large";
    default: return "Internal Server Error";
    }
}

static void reply(websrv_conn_t *c, int status, const char *type, const char *body, size_t body_len, bool is_page)
{
    c->head_len = (size_t)snprintf(c->head, sizeof c->head,
                                   "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\n"
                                   "Cache-Control: no-store\r\nConnection: close\r\n\r\n",
                                   status, status_text(status), type, body_len);
    if (is_page) {
        c->page_len = body_len;
        c->page = body;
        c->body_len = 0;
    } else {
        c->page = nullptr;
        memcpy(c->body, body, body_len);
        c->body_len = body_len;
    }
    c->sent = 0;
    c->replying = true;
}

static void error_reply(websrv_conn_t *c, int status, const char *code)
{
    char b[64];
    int n = snprintf(b, sizeof b, "{\"error\":\"%s\"}", code);
    reply(c, status, "application/json", b, (size_t)n, false);
}

/* Content-Length of the header block `h` (length `n`), 0 when absent. */
static size_t content_length(const char *h, size_t n)
{
    static const char NAME[] = "content-length:";
    for (size_t i = 0; i + sizeof NAME < n; i++) {
        if ((i == 0 || h[i - 1] == '\n') && strncasecmp(h + i, NAME, sizeof NAME - 1) == 0) {
            return (size_t)strtoul(h + i + sizeof NAME - 1, nullptr, 10);
        }
    }
    return 0;
}

/* Finds header `name` (lower case, with its colon) in the header block `h`: its trimmed value is *value, *len long
 * (not terminated). False when the header is absent. */
static bool header_find(const char *h, size_t n, const char *name, const char **value, size_t *len)
{
    size_t nl = strlen(name);
    for (size_t i = 0; i + nl < n; i++) {
        if ((i == 0 || h[i - 1] == '\n') && strncasecmp(h + i, name, nl) == 0) {
            const char *v = h + i + nl;
            while (*v == ' ' || *v == '\t') {
                v++;
            }
            size_t l = strcspn(v, "\r\n");
            while (l > 0 && (v[l - 1] == ' ' || v[l - 1] == '\t')) {
                l--;
            }
            *value = v;
            *len = l;
            return true;
        }
    }
    return false;
}

/* The value of header `name` copied into `out`; false when absent or too long for `cap`. */
static bool header_value(const char *h, size_t n, const char *name, char *out, size_t cap)
{
    const char *v;
    size_t len;
    if (!header_find(h, n, name, &v, &len) || len >= cap) {
        return false;
    }
    memcpy(out, v, len);
    out[len] = '\0';
    return true;
}

/* No Origin header (a native client such as the agent) or this server's own page. Anything else is another web
 * page trying to reach the device through the visitor's browser. An Origin that is present is compared as it is, at
 * any length: one that is too long to be ours is refused, never waved through. */
static bool origin_ok(const websrv_t *w, const char *h, size_t n)
{
    const char *origin;
    size_t len;
    if (!header_find(h, n, "origin:", &origin, &len)) {
        return true;
    }
    char local[32], loop[32];
    snprintf(local, sizeof local, "localhost:%u", (unsigned)w->port);
    snprintf(loop, sizeof loop, "127.0.0.1:%u", (unsigned)w->port);
    const char *const own[] = {local, loop};
    return web_service_origin_ok(origin, len, own, 2);
}

static void ws_drop(websrv_t *w)
{
    if (w->ws.sock >= 0) {
        shutdown((SOCK_T)w->ws.sock, 1);   /* send what is queued (the close frame) and a FIN, instead of a reset */
        SOCK_CLOSE(w->ws.sock);
    }
    w->ws.sock = -1;
    w->ws.in_len = 0;
    w->ws.msg_len = 0;
    w->ws.have_msg = false;
}

/* Answers a GET /ws that asks to upgrade: the 101 reply, then the connection becomes the agent link. */
static void ws_upgrade(websrv_t *w, websrv_conn_t *c, const char *key, size_t head_len)
{
    char accept[WS_ACCEPT_MAX];
    ws_accept_key(key, accept);
    char reply_text[200];
    int  n = snprintf(reply_text, sizeof reply_text,
                      "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                      "Sec-WebSocket-Accept: %s\r\n\r\n", accept);
    if (send((SOCK_T)c->sock, reply_text, n, 0) != n) {
        error_reply(c, 500, "upgrade_failed");
        return;
    }
    ws_drop(w);   /* a new agent replaces the old link */
    w->ws.sock = c->sock;
    w->ws.session++;
    size_t extra = c->in_len > head_len ? c->in_len - head_len : 0;   /* a frame sent right behind the request */
    if (extra > 0 && extra <= sizeof w->ws.in) {
        memcpy(w->ws.in, c->in + head_len, extra);
        w->ws.in_len = extra;
    }
    c->sock = -1;   /* the slot is free; the socket now belongs to the WebSocket */
    c->in_len = 0;
    c->replying = false;
}

/* Looks at what has arrived. Returns true once the request is complete and a reply is ready. */
static bool try_request(websrv_t *w, websrv_conn_t *c)
{
    c->in[c->in_len] = '\0';
    char *end = strstr(c->in, "\r\n\r\n");
    if (!end) {
        if (c->in_len >= WEBSRV_REQUEST_MAX - 1) {
            error_reply(c, 413, "too_large");
            return true;
        }
        return false;
    }
    size_t head_len = (size_t)(end - c->in) + 4;
    size_t want = content_length(c->in, head_len);
    if (want > WEBSRV_REQUEST_MAX - 1 - head_len) {
        error_reply(c, 413, "too_large");
        return true;
    }
    if (c->in_len < head_len + want) {
        return false;
    }

    char method[12] = "", path[200] = "";
    if (sscanf(c->in, "%11s %199s", method, path) != 2) {
        error_reply(c, 400, "bad_request");
        return true;
    }
    char key[64], upgrade[24];
    web_route_t route = web_service_route(method, path);
    if (route == WEB_ROUTE_AGENT) {
        if (!origin_ok(w, c->in, head_len)) {
            error_reply(c, 403, "forbidden_origin");
        } else if (header_value(c->in, head_len, "upgrade:", upgrade, sizeof upgrade) && strncasecmp(upgrade, "websocket", 9) == 0 &&
            header_value(c->in, head_len, "sec-websocket-key:", key, sizeof key)) {
            ws_upgrade(w, c, key, head_len);
        } else {
            error_reply(c, 400, "websocket_expected");
        }
        return true;
    }
    if (route == WEB_ROUTE_WATCHLIST_PAGE) {
        reply(c, 200, "text/html; charset=utf-8", w->page, w->page_len, true);
        return true;
    }
    if (route == WEB_ROUTE_PRINTER_PAGE && w->extra_page != nullptr) {
        reply(c, 200, "text/html; charset=utf-8", w->extra_page, w->extra_len, true);
        return true;
    }
    char out[WEBSRV_REPLY_MAX];
    int status = w->handler(w->ctx, method, path, c->in + head_len, want, out, sizeof out);
    reply(c, status, "application/json", out, strlen(out), false);
    return true;
}

static bool send_some(websrv_conn_t *c)
{
    size_t total = c->head_len + (c->page ? c->page_len : c->body_len);
    while (c->sent < total) {
        const char *p;
        size_t n;
        if (c->sent < c->head_len) {
            p = c->head + c->sent;
            n = c->head_len - c->sent;
        } else {
            size_t off = c->sent - c->head_len;
            p = (c->page ? c->page : c->body) + off;
            n = total - c->sent;
        }
        int r = send((SOCK_T)c->sock, p, (int)n, 0);
        if (r < 0) {
            return SOCK_BLOCKED();   /* try again next turn; any other error ends the connection */
        }
        c->sent += (size_t)r;
    }
    return true;
}

/* ---- the agent's WebSocket ---- */

static bool ws_send_frame(websrv_t *w, uint8_t opcode, const void *data, size_t len)
{
    uint8_t frame[WEBSRV_WS_MSG_MAX + WS_HEADER_MAX];
    size_t  n = ws_write_frame(opcode, data, len, frame, sizeof frame);
    if (w->ws.sock < 0 || n == 0) {
        return false;
    }
    return send((SOCK_T)w->ws.sock, (const char *)frame, (int)n, 0) == (int)n;
}

static void ws_poll(websrv_t *w)
{
    websrv_ws_t *s = &w->ws;
    if (s->sock < 0) {
        return;
    }
    if (s->in_len < sizeof s->in) {
        int r = recv((SOCK_T)s->sock, (char *)s->in + s->in_len, (int)(sizeof s->in - s->in_len), 0);
        if (r > 0) {
            s->in_len += (size_t)r;
        } else if (r == 0 || !SOCK_BLOCKED()) {
            ws_drop(w);
            return;
        }
    }
    while (!s->have_msg && s->in_len > 0) {   /* one message waits for recv at a time; the rest stays queued */
        ws_frame_t  f;
        ws_status_t st = ws_read_frame(s->in, s->in_len, WEBSRV_WS_MSG_MAX, &f, s->msg);
        if (st == WS_NEED_MORE) {
            break;
        }
        if (st != WS_FRAME) {   /* a bad or oversized frame: the protocol closes the link */
            (void)ws_send_frame(w, WS_OP_CLOSE, "\x03\xEA", 2);   /* 1002 protocol error */
            ws_drop(w);
            return;
        }
        memmove(s->in, s->in + f.consumed, s->in_len - f.consumed);
        s->in_len -= f.consumed;
        if (f.opcode == WS_OP_TEXT && f.fin) {
            s->msg_len = f.len;
            s->have_msg = true;
        } else if (f.opcode == WS_OP_PING) {
            (void)ws_send_frame(w, WS_OP_PONG, s->msg, f.len);
        } else if (f.opcode == WS_OP_CLOSE) {
            (void)ws_send_frame(w, WS_OP_CLOSE, s->msg, f.len > 2 ? 2 : f.len);
            ws_drop(w);
            return;
        } else if (f.opcode != WS_OP_PONG) {   /* binary and fragmented messages are not part of the protocol */
            (void)ws_send_frame(w, WS_OP_CLOSE, "\x03\xEB", 2);   /* 1003 unsupported data */
            ws_drop(w);
            return;
        }
    }
}

static bool ws_connected(void *ctx)
{
    return ((websrv_t *)ctx)->ws.sock >= 0;
}

static size_t ws_recv(void *ctx, char *buf, size_t cap)
{
    websrv_ws_t *s = &((websrv_t *)ctx)->ws;
    if (!s->have_msg) {
        return 0;
    }
    size_t n = s->msg_len;
    s->have_msg = false;
    if (n > cap) {
        return cap;   /* too long for the caller: dropped, and the caller can tell */
    }
    memcpy(buf, s->msg, n);
    return n;
}

static uint32_t ws_session(void *ctx)
{
    return ((websrv_t *)ctx)->ws.session;
}

static bool ws_send_msg(void *ctx, const char *msg, size_t len)
{
    return ws_send_frame(ctx, WS_OP_TEXT, msg, len);
}

static void ws_close_link(void *ctx)
{
    websrv_t *w = ctx;
    (void)ws_send_frame(w, WS_OP_CLOSE, "\x03\xE8", 2);   /* 1000 normal */
    ws_drop(w);
}

const hal_pclink_t *websrv_pclink(websrv_t *w)
{
    return &w->pclink;
}

void websrv_poll(websrv_t *w, uint32_t now_ms)
{
    if (w->listener < 0) {
        return;
    }
    for (;;) {   /* new connections */
        intptr_t s = (intptr_t)accept((SOCK_T)w->listener, nullptr, nullptr);
        if (s < 0) {
            break;
        }
        websrv_conn_t *free_slot = nullptr;
        for (int i = 0; i < WEBSRV_MAX_CONNS && !free_slot; i++) {
            free_slot = w->conns[i].sock < 0 ? &w->conns[i] : nullptr;
        }
        if (!free_slot || !set_nonblocking(s)) {
            SOCK_CLOSE(s);
            continue;
        }
        free_slot->sock = s;
        free_slot->in_len = 0;
        free_slot->replying = false;
        free_slot->last_ms = now_ms;
    }
    for (int i = 0; i < WEBSRV_MAX_CONNS; i++) {
        websrv_conn_t *c = &w->conns[i];
        if (c->sock < 0) {
            continue;
        }
        if (!c->replying) {
            int r = recv((SOCK_T)c->sock, c->in + c->in_len, (int)(WEBSRV_REQUEST_MAX - 1 - c->in_len), 0);
            if (r > 0) {
                c->in_len += (size_t)r;
                c->last_ms = now_ms;
                if (!try_request(w, c)) {
                    continue;
                }
                if (c->sock < 0) {   /* it became the WebSocket */
                    continue;
                }
            } else if (r == 0 || !SOCK_BLOCKED()) {
                drop(c);   /* closed by the browser, or an error */
                continue;
            }
        }
        if (c->replying) {
            if (!send_some(c) || c->sent >= c->head_len + (c->page ? c->page_len : c->body_len)) {
                drop(c);
                continue;
            }
        }
        if ((int32_t)(now_ms - c->last_ms) > (int32_t)WEBSRV_IDLE_MS) {
            drop(c);
        }
    }
    ws_poll(w);
}

void websrv_close(websrv_t *w)
{
    if (w->listener < 0) {   /* never opened (or already closed): the slots hold no sockets */
        return;
    }
    for (int i = 0; i < WEBSRV_MAX_CONNS; i++) {
        drop(&w->conns[i]);
    }
    ws_drop(w);
    if (w->listener >= 0) {
        SOCK_CLOSE(w->listener);
        w->listener = -1;
    }
}
