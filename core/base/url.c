#include "base/url.h"

#include <string.h>

bool url_split_https(const char *url, url_parts_t *out)
{
    static const char SCHEME[] = "https://";
    if (url == nullptr || strncmp(url, SCHEME, sizeof SCHEME - 1) != 0) {
        return false;
    }
    for (const char *p = url; *p != '\0'; p++) {
        if ((unsigned char)*p <= ' ' || *p == 0x7F) {
            return false;
        }
    }
    const char *host = url + sizeof SCHEME - 1;
    size_t n = strcspn(host, "/?#:@");
    if (n == 0 || n >= sizeof out->host || host[n] == '@' || host[n] == '#') {
        return false;
    }
    const char *rest = host + n;
    uint32_t port = 443;
    if (*rest == ':') {
        port = 0;
        for (rest++; *rest >= '0' && *rest <= '9' && port <= 65535; rest++) {
            port = port * 10 + (uint32_t)(*rest - '0');
        }
        if (port == 0 || port > 65535 || (*rest != '\0' && *rest != '/' && *rest != '?')) {
            return false;
        }
    }
    memcpy(out->host, host, n);
    out->host[n] = '\0';
    out->port = (uint16_t)port;
    out->path = rest;
    return true;
}

uint32_t url_retry_after_ms(const char *value, size_t len)
{
    size_t i = 0;
    while (i < len && value[i] == ' ') {
        i++;
    }
    uint32_t seconds = 0;
    size_t digits = 0;
    for (; i < len && value[i] >= '0' && value[i] <= '9' && seconds < 24u * 3600u; i++, digits++) {
        seconds = seconds * 10 + (uint32_t)(value[i] - '0');
    }
    while (i < len && value[i] == ' ') {
        i++;
    }
    return digits > 0 && i == len && seconds < 24u * 3600u ? seconds * 1000u : 0;
}
