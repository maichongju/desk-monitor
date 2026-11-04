#include "place/place.h"

#include <stdio.h>
#include <string.h>

/* U+00C0..U+00FF, then U+0100..U+017F: the plain-letter spelling of each (empty = dropped). */
static const char *const FOLD_LATIN1[64] = {
    "A", "A", "A", "A", "A", "A", "AE", "C", "E", "E", "E", "E", "I", "I", "I", "I",
    "D", "N", "O", "O", "O", "O", "O", "", "O", "U", "U", "U", "U", "Y", "Th", "ss",
    "a", "a", "a", "a", "a", "a", "ae", "c", "e", "e", "e", "e", "i", "i", "i", "i",
    "d", "n", "o", "o", "o", "o", "o", "", "o", "u", "u", "u", "u", "y", "th", "y",
};

static const char *const FOLD_EXT_A[128] = {
    "A", "a", "A", "a", "A", "a", "C", "c", "C", "c", "C", "c", "C", "c", "D", "d",
    "D", "d", "E", "e", "E", "e", "E", "e", "E", "e", "E", "e", "G", "g", "G", "g",
    "G", "g", "G", "g", "H", "h", "H", "h", "I", "i", "I", "i", "I", "i", "I", "i",
    "I", "i", "IJ", "ij", "J", "j", "K", "k", "k", "L", "l", "L", "l", "L", "l", "L",
    "l", "L", "l", "N", "n", "N", "n", "N", "n", "n", "N", "n", "O", "o", "O", "o",
    "O", "o", "OE", "oe", "R", "r", "R", "r", "R", "r", "S", "s", "S", "s", "S", "s",
    "S", "s", "T", "t", "T", "t", "T", "t", "U", "u", "U", "u", "U", "u", "U", "u",
    "U", "u", "U", "u", "W", "w", "Y", "y", "Y", "Z", "z", "Z", "z", "Z", "z", "s",
};

void place_fold_ascii(char *s)
{
    const unsigned char *in = (const unsigned char *)s;
    char *out = s;   /* never ahead of `in`: every replacement is at most as long as what it replaces */
    while (*in != '\0') {
        const char *rep = nullptr;
        if (*in < 0x80) {
            *out++ = (char)*in++;
            continue;
        }
        if (in[0] >= 0xC3 && in[0] <= 0xC5 && (in[1] & 0xC0) == 0x80) {
            unsigned cp = ((unsigned)(in[0] & 0x1F) << 6) | (in[1] & 0x3F);
            if (cp >= 0xC0 && cp <= 0xFF) {
                rep = FOLD_LATIN1[cp - 0xC0];
            } else if (cp >= 0x100 && cp <= 0x17F) {
                rep = FOLD_EXT_A[cp - 0x100];
            }
            in += 2;
        } else {
            in++;   /* anything else: skip this byte, and with it the rest of its sequence as it comes */
        }
        for (; rep != nullptr && *rep != '\0'; rep++) {
            *out++ = *rep;
        }
    }
    *out = '\0';
}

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
