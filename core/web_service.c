#include "web_service.h"

#include <string.h>

#include "printer/printer_setup_api.h"
#include "webapi.h"

web_route_t web_service_route(const char *method, const char *path)
{
    if (strcmp(method, "GET") != 0) {
        return WEB_ROUTE_API;
    }
    if (strcmp(path, "/") == 0 || strcmp(path, "/index.html") == 0) {
        return WEB_ROUTE_WATCHLIST_PAGE;
    }
    if (strcmp(path, "/printer-setup") == 0) {
        return WEB_ROUTE_PRINTER_PAGE;
    }
    return strcmp(path, "/ws") == 0 ? WEB_ROUTE_AGENT : WEB_ROUTE_API;
}

int web_service_api(const web_service_t *w, const char *method, const char *path, const char *body, size_t body_len,
                    uint32_t now_ms, char *out, size_t cap)
{
    int status = printer_setup_api_handle(w->printer, method, path, body, body_len, out, cap);   /* 0: not its path */
    return status != 0 ? status : webapi_handle(w->settings, method, path, body, body_len, now_ms, out, cap);
}

bool web_service_origin_ok(const char *origin, size_t len, const char *const *hosts, size_t count)
{
    static const char SCHEME[] = "http://";
    constexpr size_t  S = sizeof SCHEME - 1;
    if (len <= S || memcmp(origin, SCHEME, S) != 0) {
        return false;
    }
    for (size_t i = 0; i < count; i++) {
        if (hosts[i] != nullptr && strlen(hosts[i]) == len - S && memcmp(origin + S, hosts[i], len - S) == 0) {
            return true;
        }
    }
    return false;
}
