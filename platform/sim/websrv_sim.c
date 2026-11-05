#include "websrv_sim.h"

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
    if (strcmp(method, "GET") == 0 && (strcmp(path, "/") == 0 || strcmp(path, "/index.html") == 0)) {
        reply(c, 200, "text/html; charset=utf-8", w->page, w->page_len, true);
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
}

void websrv_close(websrv_t *w)
{
    if (w->listener < 0) {   /* never opened (or already closed): the slots hold no sockets */
        return;
    }
    for (int i = 0; i < WEBSRV_MAX_CONNS; i++) {
        drop(&w->conns[i]);
    }
    if (w->listener >= 0) {
        SOCK_CLOSE(w->listener);
        w->listener = -1;
    }
}
