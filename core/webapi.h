/* The web page's API: what the page may read and change, as one function that takes a request and gives
 * a status and JSON text. It knows nothing about sockets, so the simulator's server and the board's
 * esp_http_server are thin adapters around it, and all of it is tested on the PC. Pure C.
 *
 * v1 has no login (architecture.md 4.1) and exposes the stocks watchlist only. Anything else in
 * settings.c stays touch-only.
 *
 *   GET   /api/state     { "proto", "version", "settings": {"st.list": [...]}, "limits": {...} }
 *   PATCH /api/settings  { "st.list": ["AAPL", "RY.TO"] }
 *
 * A PATCH replaces the whole list or changes nothing: a bad symbol, a duplicate, more than STOCKS_MAX or
 * a list that is not an array answers 400 {"error":"bad_value","keys":["st.list"]}. A body without
 * "st.list" is 400 {"error":"no_settings"}. A good PATCH answers 200 with the same body as
 * GET /api/state. Every body, error or not, is JSON. */
#ifndef WEBAPI_H
#define WEBAPI_H

#include <stddef.h>
#include <stdint.h>

#include "settings.h"

#ifdef __cplusplus
extern "C" {
#endif

constexpr int WEBAPI_PROTO = 1;

/* A reply never needs more than this (eight symbols and the limit). */
constexpr size_t WEBAPI_REPLY_MAX = 768;

/* Handles one request. `path` may carry a query string, which is ignored; `body` need not be
 * terminated. Writes the JSON reply into `out` (always terminated, `cap` at least WEBAPI_REPLY_MAX)
 * and returns the HTTP status: 200, 400, 404, 405 or 500. */
int webapi_handle(settings_t *s, const char *method, const char *path, const char *body, size_t body_len,
                  uint32_t now_ms, char *out, size_t cap);

#ifdef __cplusplus
}
#endif
#endif
