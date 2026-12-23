/* The simulator's web server: plain HTTP/1.1 over non-blocking sockets, no library. It serves one fixed
 * page at "/" and hands every other request to a handler (core/webapi.c in the simulator). Polled from
 * the main loop, so it needs no thread. It listens on the loopback address only: v1 has no login, and a
 * development PC should not offer its settings to the network. The board's version is esp_http_server
 * behind the same handler; which path
 * is what is core/web_service.h for both.
 *
 * It also accepts one WebSocket at /ws, the PC agent's link, and exposes it as a hal_pclink_t (protocol/README.md).
 * One message is one text frame; a new connection replaces the old one, since an agent that reconnects after a
 * drop often arrives before the old socket is seen to be dead. A browser page cannot be stopped from opening a
 * WebSocket to localhost by the same-origin rules, so a request that carries an Origin header is refused unless it
 * is this server's own page; the native agent sends none. */
#ifndef WEBSRV_SIM_H
#define WEBSRV_SIM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "hal.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Answers one request: writes a JSON body into `out` (size `cap`) and returns the HTTP status. */
typedef int (*websrv_handler_t)(void *ctx, const char *method, const char *path, const char *body, size_t body_len,
                                char *out, size_t cap);

constexpr int WEBSRV_MAX_CONNS = 4;
constexpr size_t WEBSRV_REQUEST_MAX = 4096;   /* headers and body together */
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

constexpr size_t WEBSRV_WS_MSG_MAX = 4096;   /* PCLINK_MAX_MSG; a longer message closes the link */

typedef struct {
    intptr_t sock;       /* -1 when no agent is connected */
    uint8_t  in[WEBSRV_WS_MSG_MAX + 64];   /* bytes read and not yet parsed */
    size_t   in_len;
    uint8_t  msg[WEBSRV_WS_MSG_MAX];       /* the next message for recv, when have_msg */
    size_t   msg_len;
    bool     have_msg;
    uint32_t session;    /* counts the connections taken */
} websrv_ws_t;

typedef struct {
    intptr_t         listener;   /* -1 when not listening */
    uint16_t         port;
    const char      *page;       /* served at "/" and "/index.html", not copied */
    size_t           page_len;
    const char      *extra_page;   /* the printer setup page (websrv_add_page); nullptr = none */
    size_t           extra_len;
    websrv_handler_t handler;
    void            *ctx;
    websrv_conn_t    conns[WEBSRV_MAX_CONNS];
    websrv_ws_t      ws;
    hal_pclink_t     pclink;
} websrv_t;

/* Starts listening on 127.0.0.1:`port`. False when the port is taken or sockets are unavailable. */
bool websrv_open(websrv_t *w, uint16_t port, const char *page, size_t page_len, websrv_handler_t handler, void *ctx);

/* Serves the printer setup page too, at the path core/web_service.h gives it. Not copied. */
void websrv_add_page(websrv_t *w, const char *page, size_t page_len);

/* Accepts, reads, answers and closes whatever is ready; never blocks. Call every loop turn. */
void websrv_poll(websrv_t *w, uint32_t now_ms);

/* The agent's WebSocket as the PC link. Valid after websrv_open; the pointer stays the same. */
const hal_pclink_t *websrv_pclink(websrv_t *w);

void websrv_close(websrv_t *w);

#ifdef __cplusplus
}
#endif
#endif
