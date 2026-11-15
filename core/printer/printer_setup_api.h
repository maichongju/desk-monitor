/* The web API for setting up the printer, next to webapi.h's watchlist API but kept apart from it: the watchlist page
 * stays what it was, and this is only for the setup page the device serves while its window is open
 * (docs/printer-design.md section 3). Knows nothing about sockets. Pure C.
 *
 *   GET  /api/printer/status   { "set": bool, "open": bool, "serial": "22E8***0001", "name": "P2S", "region": "global", "expires": 0, "added": 1800000000 }
 *   POST /api/printer/setup    { "code": "123456", "token": "...", "serial": "22E...", "region": "global" | "cn" }
 *
 * The status never carries the token, the user id or the code. A good setup answers 200 {"ok":true}. Errors are
 * {"error": ...}: 400 `bad_json`, `bad_token`, `bad_serial`, `bad_region`; 403 `wrong_code` (with `tries_left`)
 * or `closed`; 500 `not_saved`. Every body, error or not, is JSON. */
#ifndef PRINTER_SETUP_API_H
#define PRINTER_SETUP_API_H

#include <stddef.h>

#include "printer/printer_setup.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The largest request body this reads: a token, a serial, a code and the JSON around them. */
constexpr size_t PRINTER_SETUP_API_BODY_MAX = 1800;

/* Handles one request under /api/printer/. Returns 0 when `path` is not one of this API's (the caller goes on to its
 * own routes), otherwise the HTTP status, with the JSON reply in `out` (always terminated; `cap` at least 160). */
int printer_setup_api_handle(printer_setup_t *s, const char *method, const char *path, const char *body, size_t body_len,
                             char *out, size_t cap);

#ifdef __cplusplus
}
#endif
#endif
