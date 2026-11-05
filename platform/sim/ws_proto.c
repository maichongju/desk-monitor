#include "ws_proto.h"

#include <string.h>

/* ---- SHA-1 (RFC 3174): only used for the handshake, so it is the plain one-block-at-a-time version ---- */

typedef struct {
    uint32_t h[5];
    uint8_t  block[64];
    size_t   fill;
    uint64_t total;
} sha1_t;

static uint32_t rol(uint32_t v, int n)
{
    return (v << n) | (v >> (32 - n));
}

static void sha1_block(sha1_t *s, const uint8_t *p)
{
    uint32_t w[80];
    for (int i = 0; i < 16; i++) {
        w[i] = (uint32_t)p[4 * i] << 24 | (uint32_t)p[4 * i + 1] << 16 | (uint32_t)p[4 * i + 2] << 8 | p[4 * i + 3];
    }
    for (int i = 16; i < 80; i++) {
        w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    }
    uint32_t a = s->h[0], b = s->h[1], c = s->h[2], d = s->h[3], e = s->h[4];
    for (int i = 0; i < 80; i++) {
        uint32_t f, k;
        if (i < 20) {
            f = (b & c) | (~b & d);
            k = 0x5A827999;
        } else if (i < 40) {
            f = b ^ c ^ d;
            k = 0x6ED9EBA1;
        } else if (i < 60) {
            f = (b & c) | (b & d) | (c & d);
            k = 0x8F1BBCDC;
        } else {
            f = b ^ c ^ d;
            k = 0xCA62C1D6;
        }
        uint32_t t = rol(a, 5) + f + e + k + w[i];
        e = d;
        d = c;
        c = rol(b, 30);
        b = a;
        a = t;
    }
    s->h[0] += a;
    s->h[1] += b;
    s->h[2] += c;
    s->h[3] += d;
    s->h[4] += e;
}

static void sha1_init(sha1_t *s)
{
    *s = (sha1_t){.h = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0}};
}

static void sha1_add(sha1_t *s, const void *data, size_t n)
{
    const uint8_t *p = data;
    s->total += n;
    while (n > 0) {
        size_t take = 64 - s->fill < n ? 64 - s->fill : n;
        memcpy(s->block + s->fill, p, take);
        s->fill += take;
        p += take;
        n -= take;
        if (s->fill == 64) {
            sha1_block(s, s->block);
            s->fill = 0;
        }
    }
}

static void sha1_done(sha1_t *s, uint8_t out[20])
{
    uint64_t bits = s->total * 8;
    uint8_t  pad = 0x80;
    sha1_add(s, &pad, 1);
    pad = 0;
    while (s->fill != 56) {
        sha1_add(s, &pad, 1);
    }
    uint8_t len[8];
    for (int i = 0; i < 8; i++) {
        len[i] = (uint8_t)(bits >> (56 - 8 * i));
    }
    sha1_add(s, len, 8);
    for (int i = 0; i < 5; i++) {
        out[4 * i] = (uint8_t)(s->h[i] >> 24);
        out[4 * i + 1] = (uint8_t)(s->h[i] >> 16);
        out[4 * i + 2] = (uint8_t)(s->h[i] >> 8);
        out[4 * i + 3] = (uint8_t)s->h[i];
    }
}

void ws_accept_key(const char *client_key, char out[WS_ACCEPT_MAX])
{
    static const char GUID[] = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
    static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    uint8_t d[20];
    sha1_t  s;
    sha1_init(&s);
    sha1_add(&s, client_key, strlen(client_key));
    sha1_add(&s, GUID, sizeof GUID - 1);
    sha1_done(&s, d);
    /* 20 bytes: six groups of three bytes, then two bytes that end in one '=' */
    size_t o = 0;
    for (int i = 0; i < 18; i += 3) {
        uint32_t v = (uint32_t)d[i] << 16 | (uint32_t)d[i + 1] << 8 | d[i + 2];
        out[o++] = B64[v >> 18];
        out[o++] = B64[(v >> 12) & 63];
        out[o++] = B64[(v >> 6) & 63];
        out[o++] = B64[v & 63];
    }
    uint32_t v = (uint32_t)d[18] << 16 | (uint32_t)d[19] << 8;
    out[o++] = B64[v >> 18];
    out[o++] = B64[(v >> 12) & 63];
    out[o++] = B64[(v >> 6) & 63];
    out[o++] = '=';
    out[o] = '\0';
}

/* ---- frames ---- */

ws_status_t ws_read_frame(const uint8_t *in, size_t in_len, size_t max_payload, ws_frame_t *f, uint8_t *payload)
{
    if (in_len < 2) {
        return WS_NEED_MORE;
    }
    uint8_t b0 = in[0], b1 = in[1];
    bool    control = (b0 & 0x08) != 0;
    if ((b0 & 0x70) != 0 || !(b1 & 0x80)) {   /* reserved bits set, or a client frame that is not masked */
        return WS_BAD;
    }
    uint64_t len = b1 & 0x7F;
    size_t   pos = 2;
    if (len == 126) {
        if (in_len < 4) {
            return WS_NEED_MORE;
        }
        len = (uint64_t)in[2] << 8 | in[3];
        pos = 4;
    } else if (len == 127) {
        if (in_len < 10) {
            return WS_NEED_MORE;
        }
        len = 0;
        for (int i = 0; i < 8; i++) {
            len = len << 8 | in[2 + i];
        }
        pos = 10;
    }
    if (control && (len > 125 || !(b0 & 0x80))) {   /* control frames are short and never fragmented */
        return WS_BAD;
    }
    if (len > max_payload) {
        return WS_TOO_BIG;
    }
    if (in_len < pos + 4 + len) {
        return WS_NEED_MORE;
    }
    const uint8_t *mask = in + pos;
    const uint8_t *data = mask + 4;
    for (size_t i = 0; i < len; i++) {
        payload[i] = data[i] ^ mask[i & 3];
    }
    *f = (ws_frame_t){.opcode = b0 & 0x0F, .fin = (b0 & 0x80) != 0, .len = (size_t)len, .consumed = pos + 4 + (size_t)len};
    return WS_FRAME;
}

size_t ws_write_frame(uint8_t opcode, const void *payload, size_t len, uint8_t *out, size_t cap)
{
    size_t head = len < 126 ? 2 : (len <= 0xFFFF ? 4 : 10);
    if (cap < head + len) {
        return 0;
    }
    out[0] = 0x80 | (opcode & 0x0F);
    if (len < 126) {
        out[1] = (uint8_t)len;
    } else if (len <= 0xFFFF) {
        out[1] = 126;
        out[2] = (uint8_t)(len >> 8);
        out[3] = (uint8_t)len;
    } else {
        out[1] = 127;
        for (int i = 0; i < 8; i++) {
            out[2 + i] = (uint8_t)((uint64_t)len >> (56 - 8 * i));
        }
    }
    if (len > 0) {
        memcpy(out + head, payload, len);
    }
    return head + len;
}
