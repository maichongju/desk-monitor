#include "base/net_status.h"

net_result_t net_result(net_status_t status)
{
    return (net_result_t){.status = status};
}

net_result_t net_from_http(hal_http_result_t r)
{
    net_result_t out = {.http_code = r.status, .retry_after_ms = r.retry_after_ms, .platform_code = r.platform_code};
    switch (r.err) {
    case HAL_HTTP_OK:
        out.status = NET_OK;
        break;
    case HAL_HTTP_ERR_NETWORK:
        out.status = NET_NO_CONNECTION;
        break;
    case HAL_HTTP_ERR_TIMEOUT:
        out.status = NET_TIMEOUT;
        break;
    case HAL_HTTP_ERR_STATUS:
        out.status = r.status == 404 ? NET_NOT_FOUND : r.status == 429 ? NET_RATE_LIMITED : NET_SERVER_ERROR;
        break;
    case HAL_HTTP_ERR_ABORTED:
        out.status = NET_BAD_REPLY;   /* the caller's buffer refused the data: the reply was too big */
        break;
    case HAL_HTTP_ERR_OTHER:
        out.status = NET_ERROR_OTHER;
        break;
    case HAL_HTTP_ERR_CANCELLED:
        out.status = NET_CANCELLED;
        break;
    }
    /* A value the enum above does not know (a newer platform layer): still a defined status, never a silent success. */
    if ((unsigned)r.err > (unsigned)HAL_HTTP_ERR_CANCELLED) {
        out.status = NET_ERROR_OTHER;
    }
    if (out.status != NET_RATE_LIMITED) {
        out.retry_after_ms = 0;
    }
    if (out.status != NET_ERROR_OTHER && out.status != NET_NO_CONNECTION) {
        out.platform_code = 0;
    }
    return out;
}

bool net_succeeded(net_result_t r)
{
    return r.status == NET_OK || r.status == NET_NOT_FOUND;
}

const char *net_status_name(net_status_t status)
{
    switch (status) {
    case NET_OK:            return "ok";
    case NET_NOT_FOUND:     return "not found";
    case NET_NO_CONNECTION: return "no connection";
    case NET_TIMEOUT:       return "timeout";
    case NET_RATE_LIMITED:  return "rate limited";
    case NET_SERVER_ERROR:  return "server error";
    case NET_BAD_REPLY:     return "bad reply";
    case NET_CANCELLED:     return "cancelled";
    case NET_ERROR_OTHER:   return "other error";
    case NET_STATUS_COUNT:  break;
    }
    return "?";
}
