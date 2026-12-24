/* The two small pieces of HTTP a platform without a client library needs: taking an https URL apart, and reading a
 * Retry-After header. Pure C. */
#ifndef URL_H
#define URL_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

constexpr size_t URL_HOST_MAX = 96;

typedef struct {
    char        host[URL_HOST_MAX];
    uint16_t    port;
    const char *path;   /* into the URL given: the path and query, or "" when there is neither */
} url_parts_t;

/* Splits "https://host[:port][/path][?query]". False for any other scheme, a user name, or a host that is empty or too
 * long, and for a URL with a space or a control character (it would end the request line early). */
[[nodiscard]] bool url_split_https(const char *url, url_parts_t *out);

/* The wait a Retry-After header asks for, in milliseconds: a number of seconds below a day. 0 for anything else (a date
 * is not read). */
uint32_t url_retry_after_ms(const char *value, size_t len);

#ifdef __cplusplus
}
#endif
#endif
