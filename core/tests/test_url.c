/* Taking an https URL apart, and Retry-After. */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "base/url.h"

int main(void)
{
    url_parts_t u;
    assert(url_split_https("https://api.example.com/v1/x?a=1&b=2", &u));
    assert(!strcmp(u.host, "api.example.com") && u.port == 443 && !strcmp(u.path, "/v1/x?a=1&b=2"));
    assert(url_split_https("https://example.com", &u) && !strcmp(u.path, ""));
    assert(url_split_https("https://example.com?q=1", &u) && !strcmp(u.path, "?q=1"));
    assert(url_split_https("https://example.com:8443/p", &u) && u.port == 8443 && !strcmp(u.path, "/p"));

    static const char *const BAD[] = {"http://example.com/", "ftp://x", "https://", "https:///p", "https://u@example.com/",
                                      "https://example.com:0/", "https://example.com:70000/", "https://example.com:12a/",
                                      "https://example.com/a b", "https://example.com/a\r\nX: y", "https://#x", ""};
    for (size_t i = 0; i < sizeof BAD / sizeof BAD[0]; i++) {
        assert(!url_split_https(BAD[i], &u));
    }
    assert(!url_split_https(nullptr, &u));
    char longest[200] = "https://";
    memset(longest + 8, 'a', URL_HOST_MAX);
    assert(!url_split_https(longest, &u));

    assert(url_retry_after_ms("30", 2) == 30'000);
    assert(url_retry_after_ms(" 5 ", 3) == 5'000);
    assert(url_retry_after_ms("0", 1) == 0);
    assert(url_retry_after_ms("Wed, 21 Oct 2026 07:28:00 GMT", 29) == 0);
    assert(url_retry_after_ms("", 0) == 0 && url_retry_after_ms("-3", 2) == 0);
    assert(url_retry_after_ms("86400", 5) == 0 && url_retry_after_ms("86399", 5) == 86'399'000);
    assert(url_retry_after_ms("99999999999999", 14) == 0);
    printf("url: ok\n");
    return 0;
}
