/* The simulator's web server: plain HTTP/1.1 over non-blocking sockets, no library. It serves one fixed
 * page at "/" and hands every other request to a handler (core/webapi.c in the simulator). Polled from
 * the main loop, so it needs no thread. It listens on the loopback address only: v1 has no login, and a
 * development PC should not offer its settings to the network. The board's version is esp_http_server
 * behind the same handler. */
#ifndef WEBSRV_SIM_H
#define WEBSRV_SIM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Answers one request: writes a JSON body into `out` (size `cap`) and returns the HTTP status. */
typedef int (*websrv_handler_t)(void *ctx, const char *method, const char *path, const char *body, size_t body_len,
                                char *out, size_t cap);

constexpr int WEBSRV_MAX_CONNS = 4;
constexpr size_t WEBSRV_REQUEST_MAX = 2048;   /* headers and body together */
constexpr size_t WEBSRV_REPLY_MAX = 1024;     /* the largest handler body */
constexpr uint32_t WEBSRV_IDLE_MS = 5000;     /* a connection that does not finish its request is dropped */

typedef struct {
    intptr_t sock;       /* the connection's socket, -1 when the slot is free */
    char     in[WEBSRV_REQUEST_MAX];
    size_t   in_len;
    char     head[256];
    char     body[WEBSRV_REPLY_MAX];
    size_t   head_len, body_len, sent;
    const char *page;    /* when set, the body is this text instead of `body` */
    size_t   page_len;
    bool     replying;
    uint32_t last_ms;
} websrv_conn_t;

typedef struct {
    intptr_t         listener;   /* -1 when not listening */
    const char      *page;       /* served at "/" and "/index.html", not copied */
    size_t           page_len;
    websrv_handler_t handler;
    void            *ctx;
    websrv_conn_t    conns[WEBSRV_MAX_CONNS];
} websrv_t;

/* Starts listening on 127.0.0.1:`port`. False when the port is taken or sockets are unavailable. */
bool websrv_open(websrv_t *w, uint16_t port, const char *page, size_t page_len, websrv_handler_t handler, void *ctx);

/* Accepts, reads, answers and closes whatever is ready; never blocks. Call every loop turn. */
void websrv_poll(websrv_t *w, uint32_t now_ms);

void websrv_close(websrv_t *w);

#ifdef __cplusplus
}
#endif
#endif
