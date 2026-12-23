/* What the device's web server does with a request, the same for the simulator's socket server and the board's
 * esp_http_server: which paths are pages, which is the PC agent's WebSocket, who else gets an API answer, and which
 * web pages may open the WebSocket. Knows nothing about sockets. Pure C.
 *
 * The watchlist API is webapi.h, the printer setup API printer/printer_setup_api.h. A request changes settings, so
 * web_service_api() runs on the task that owns them (the UI's). */
#ifndef WEB_SERVICE_H
#define WEB_SERVICE_H

#include <stddef.h>
#include <stdint.h>

#include "printer/printer_setup.h"
#include "settings.h"

#ifdef __cplusplus
extern "C" {
#endif

constexpr size_t WEB_PATH_MAX = 200;    /* a longer path (with its query) is refused */
constexpr size_t WEB_BODY_MAX = 4096;   /* the largest request body */
constexpr size_t WEB_REPLY_MAX = 1024;  /* the largest API reply */

typedef enum : uint8_t {
    WEB_ROUTE_WATCHLIST_PAGE,   /* GET "/" or "/index.html" */
    WEB_ROUTE_PRINTER_PAGE,     /* GET "/printer-setup" */
    WEB_ROUTE_AGENT,            /* GET "/ws" */
    WEB_ROUTE_API               /* everything else: web_service_api() */
} web_route_t;

web_route_t web_service_route(const char *method, const char *path);

typedef struct {
    settings_t      *settings;
    printer_setup_t *printer;
} web_service_t;

/* Writes a JSON body into `out` (terminated; `cap` at least WEB_REPLY_MAX) and returns the HTTP status. */
int web_service_api(const web_service_t *w, const char *method, const char *path, const char *body, size_t body_len,
                    uint32_t now_ms, char *out, size_t cap);

/* True when the Origin header `origin` (`len` bytes) is "http://" and one of the device's own `hosts`. A request
 * without the header (the native agent) is not asked about. */
bool web_service_origin_ok(const char *origin, size_t len, const char *const *hosts, size_t count);

#ifdef __cplusplus
}
#endif
#endif
