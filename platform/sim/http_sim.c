#include "http_sim.h"

#include <curl/curl.h>
#include <stdatomic.h>

static atomic_bool offline;   /* set by the control panel on the main thread, read by the workers */

/* The handle of this thread for pooled requests: kept between requests so a second call to the same host reuses the
 * open connection (no new TCP and TLS handshake). Only the net manager's long-lived workers use it. */
static thread_local CURL *pooled_handle;

static hal_http_err_t map_error(CURLcode rc)
{
    switch (rc) {
    case CURLE_OPERATION_TIMEDOUT:
        return HAL_HTTP_ERR_TIMEOUT;
    case CURLE_WRITE_ERROR:
        return HAL_HTTP_ERR_ABORTED;
    case CURLE_ABORTED_BY_CALLBACK:
        return HAL_HTTP_ERR_CANCELLED;   /* the cancel hook said stop */
    case CURLE_COULDNT_RESOLVE_PROXY:
    case CURLE_COULDNT_RESOLVE_HOST:
    case CURLE_COULDNT_CONNECT:
    case CURLE_SSL_CONNECT_ERROR:
    case CURLE_SSL_CERTPROBLEM:
    case CURLE_PEER_FAILED_VERIFICATION:
    case CURLE_SEND_ERROR:
    case CURLE_RECV_ERROR:
    case CURLE_GOT_NOTHING:
    case CURLE_PARTIAL_FILE:
        return HAL_HTTP_ERR_NETWORK;
    default:
        return HAL_HTTP_ERR_OTHER;   /* the raw code goes with it in platform_code */
    }
}

typedef struct {
    hal_http_sink_t sink;
    void           *user;
    bool          (*cancelled)(void *arg);
    void           *cancel_arg;
} pump_t;

static size_t on_data(char *data, size_t size, size_t n, void *arg)
{
    pump_t *p = arg;
    size_t len = size * n;
    return p->sink(p->user, data, len) ? len : 0;   /* a short count makes curl stop with CURLE_WRITE_ERROR */
}

/* libcurl calls this about once a second at least, also while it waits to connect or for the first byte. */
static int on_progress(void *arg, curl_off_t dltotal, curl_off_t dlnow, curl_off_t ultotal, curl_off_t ulnow)
{
    (void)dltotal;
    (void)dlnow;
    (void)ultotal;
    (void)ulnow;
    const pump_t *p = arg;
    return p->cancelled != nullptr && p->cancelled(p->cancel_arg) ? 1 : 0;   /* nonzero aborts the transfer */
}

static hal_http_result_t do_get(const hal_http_req_t *req, hal_http_sink_t sink, void *user, bool pooled)
{
    if (atomic_load(&offline)) {
        return (hal_http_result_t){.err = HAL_HTTP_ERR_NETWORK};
    }
    if (req->cancelled != nullptr && req->cancelled(req->cancel_arg)) {
        return (hal_http_result_t){.err = HAL_HTTP_ERR_CANCELLED};
    }
    CURL *h;
    if (pooled && pooled_handle != nullptr) {
        h = pooled_handle;
        curl_easy_reset(h);   /* the options go, the open connections and the DNS cache stay */
    } else {
        h = curl_easy_init();
        if (pooled) {
            pooled_handle = h;
        }
    }
    if (h == nullptr) {
        return (hal_http_result_t){.err = HAL_HTTP_ERR_OTHER};
    }
    struct curl_slist *headers = nullptr;
    for (const char *const *line = req->headers; line != nullptr && *line != nullptr; line++) {
        headers = curl_slist_append(headers, *line);
    }
    pump_t pump = {.sink = sink, .user = user, .cancelled = req->cancelled, .cancel_arg = req->cancel_arg};
    if (pump.cancelled != nullptr) {
        curl_easy_setopt(h, CURLOPT_XFERINFOFUNCTION, on_progress);
        curl_easy_setopt(h, CURLOPT_XFERINFODATA, &pump);
        curl_easy_setopt(h, CURLOPT_NOPROGRESS, 0L);
    }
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
    curl_off_t retry_after_s = 0;   /* Retry-After on a 429 or 503, in seconds */
    curl_easy_getinfo(h, CURLINFO_RETRY_AFTER, &retry_after_s);
    curl_slist_free_all(headers);
    if (!pooled) {
        curl_easy_cleanup(h);
    }

    hal_http_result_t out = {.err = HAL_HTTP_OK, .status = (int)status};
    if (rc != CURLE_OK) {
        out.err = map_error(rc);
        out.platform_code = (int)rc;
    } else if (status < 200 || status > 299) {
        out.err = HAL_HTTP_ERR_STATUS;
        if (retry_after_s > 0 && retry_after_s < 24 * 3600) {
            out.retry_after_ms = (uint32_t)retry_after_s * 1000u;
        }
    }
    return out;
}

static hal_http_result_t http_get(void *ctx, const hal_http_req_t *req, hal_http_sink_t sink, void *user)
{
    (void)ctx;
    return do_get(req, sink, user, false);
}

static hal_http_result_t http_get_pooled(void *ctx, const hal_http_req_t *req, hal_http_sink_t sink, void *user)
{
    (void)ctx;
    return do_get(req, sink, user, true);
}

static const hal_http_t HTTP = {.get = http_get};
static const hal_http_t HTTP_POOLED = {.get = http_get_pooled};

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

const hal_http_t *hal_sim_http_pooled(void)
{
    return &HTTP_POOLED;
}

void hal_sim_http_set_offline(bool value)
{
    atomic_store(&offline, value);
}
