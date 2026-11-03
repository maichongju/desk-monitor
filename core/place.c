#include "place.h"

#include <stdio.h>
#include <string.h>

size_t place_label(const place_info_t *p, char *buf, size_t cap)
{
    if (cap == 0) {
        return 0;
    }
    buf[0] = '\0';
    size_t at = 0;
    const char *parts[] = {p->place.name, p->region, p->country};
    for (size_t i = 0; i < 3; i++) {
        if (parts[i][0] == '\0' || (i > 0 && strcmp(parts[i], parts[i - 1]) == 0)) {
            continue;   /* "Oslo, Oslo, Norway" reads as "Oslo, Norway" */
        }
        int n = snprintf(buf + at, cap - at, "%s%s", at > 0 ? ", " : "", parts[i]);
        if (n < 0 || (size_t)n >= cap - at) {
            buf[at] = '\0';   /* snprintf wrote a piece of the part that did not fit */
            return at;
        }
        at += (size_t)n;
    }
    return at;
}
