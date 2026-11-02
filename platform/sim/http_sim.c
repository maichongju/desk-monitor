#include "http_sim.h"

#include <curl/curl.h>

static bool offline;

static hal_http_err_t map_error(CURLcode rc)
{
    switch (rc) {
    case CURLE_OPERATION_TIMEDOUT:
        return HAL_HTTP_ERR_TIMEOUT;
    case CURLE_WRITE_ERROR:
        return HAL_HTTP_ERR_ABORTED;
    default:
        return HAL_HTTP_ERR_NETWORK;
    }
}

typedef struct {
    hal_http_sink_t sink;
    void           *user;
} pump_t;

static size_t on_data(char *data, size_t size, size_t n, void *arg)
{
    pump_t *p = arg;
    size_t len = size * n;
    return p->sink(p->user, data, len) ? len : 0;   /* a short count makes curl stop with CURLE_WRITE_ERROR */
}

static hal_http_result_t http_get(void *ctx, const hal_http_req_t *req, hal_http_sink_t sink, void *user)
{
    (void)ctx;
    if (offline) {
        return (hal_http_result_t){.err = HAL_HTTP_ERR_NETWORK};
    }
    CURL *h = curl_easy_init();
    if (h == nullptr) {
        return (hal_http_result_t){.err = HAL_HTTP_ERR_NETWORK};
    }
    struct curl_slist *headers = nullptr;
    for (const char *const *line = req->headers; line != nullptr && *line != nullptr; line++) {
        headers = curl_slist_append(headers, *line);
    }
    pump_t pump = {.sink = sink, .user = user};
    curl_easy_setopt(h, CURLOPT_URL, req->url);
    curl_easy_setopt(h, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, on_data);
    curl_easy_setopt(h, CURLOPT_WRITEDATA, &pump);
    curl_easy_setopt(h, CURLOPT_TIMEOUT_MS, (long)req->timeout_ms);
    curl_easy_setopt(h, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(h, CURLOPT_FOLLOWLOCATION, 0L);
    /* Trust the Windows certificate store, so no CA bundle path is tied to this machine. */
    curl_easy_setopt(h, CURLOPT_SSL_OPTIONS, (long)CURLSSLOPT_NATIVE_CA);

    CURLcode rc = curl_easy_perform(h);
    long status = 0;
    curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &status);
    curl_slist_free_all(headers);
    curl_easy_cleanup(h);

    hal_http_result_t out = {.err = HAL_HTTP_OK, .status = (int)status};
    if (rc != CURLE_OK) {
        out.err = map_error(rc);
    } else if (status < 200 || status > 299) {
        out.err = HAL_HTTP_ERR_STATUS;
    }
    return out;
}

static const hal_http_t HTTP = {.get = http_get};

bool hal_sim_http_init(void)
{
    return curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK;
}

void hal_sim_http_deinit(void)
{
    curl_global_cleanup();
}

const hal_http_t *hal_sim_http(void)
{
    return &HTTP;
}

void hal_sim_http_set_offline(bool value)
{
    offline = value;
}
