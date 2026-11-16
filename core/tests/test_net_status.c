#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "base/net_status.h"

static net_result_t map(hal_http_err_t err, int status)
{
    return net_from_http((hal_http_result_t){.err = err, .status = status});
}

int main(void)
{
    /* every class of the HTTP layer has its own status */
    assert(map(HAL_HTTP_OK, 200).status == NET_OK && map(HAL_HTTP_OK, 200).http_code == 200);
    assert(map(HAL_HTTP_ERR_NETWORK, 0).status == NET_NO_CONNECTION);
    assert(map(HAL_HTTP_ERR_TIMEOUT, 0).status == NET_TIMEOUT);
    assert(map(HAL_HTTP_ERR_ABORTED, 200).status == NET_BAD_REPLY);
    assert(map(HAL_HTTP_ERR_CANCELLED, 0).status == NET_CANCELLED && !net_succeeded(map(HAL_HTTP_ERR_CANCELLED, 0)));
    assert(map(HAL_HTTP_ERR_STATUS, 404).status == NET_NOT_FOUND);
    assert(map(HAL_HTTP_ERR_STATUS, 429).status == NET_RATE_LIMITED);
    assert(map(HAL_HTTP_ERR_STATUS, 500).status == NET_SERVER_ERROR);
    assert(map(HAL_HTTP_ERR_STATUS, 401).status == NET_SERVER_ERROR && map(HAL_HTTP_ERR_STATUS, 401).http_code == 401);

    /* the catch-all: an error the platform could not classify, and a value this build has never heard of, both
     * come out as NET_ERROR_OTHER and keep the raw code for the log; neither is ever a success */
    net_result_t other = net_from_http((hal_http_result_t){.err = HAL_HTTP_ERR_OTHER, .platform_code = 27});
    assert(other.status == NET_ERROR_OTHER && other.platform_code == 27 && !net_succeeded(other));
    net_result_t odd = net_from_http((hal_http_result_t){.err = (hal_http_err_t)99, .platform_code = 5});
    assert(odd.status == NET_ERROR_OTHER && odd.platform_code == 5 && !net_succeeded(odd));

    /* retry-after only travels with a rate limit; the raw code only with the two connection classes */
    net_result_t limited = net_from_http((hal_http_result_t){.err = HAL_HTTP_ERR_STATUS, .status = 429, .retry_after_ms = 7000});
    assert(limited.status == NET_RATE_LIMITED && limited.retry_after_ms == 7000);
    assert(net_from_http((hal_http_result_t){.err = HAL_HTTP_ERR_STATUS, .status = 500, .retry_after_ms = 7000}).retry_after_ms == 0);
    assert(net_from_http((hal_http_result_t){.err = HAL_HTTP_ERR_TIMEOUT, .platform_code = 28}).platform_code == 0);
    assert(net_from_http((hal_http_result_t){.err = HAL_HTTP_ERR_NETWORK, .platform_code = 6}).platform_code == 6);

    /* success is OK or a plain "not found" */
    assert(net_succeeded(net_result(NET_OK)) && net_succeeded(net_result(NET_NOT_FOUND)));
    for (int s = NET_NO_CONNECTION; s < NET_STATUS_COUNT; s++) {
        assert(!net_succeeded(net_result((net_status_t)s)));
    }

    /* every status has a name for the logs */
    for (int s = 0; s < NET_STATUS_COUNT; s++) {
        assert(strcmp(net_status_name((net_status_t)s), "?") != 0);
    }
    assert(strcmp(net_status_name(NET_STATUS_COUNT), "?") == 0);

    printf("test_net_status: ok\n");
    return 0;
}
