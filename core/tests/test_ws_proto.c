#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "ws_proto.h"

/* A masked client frame, as a browser or the agent would send it. */
static size_t client_frame(uint8_t b0, const char *text, size_t len, uint8_t *out, bool masked)
{
    static const uint8_t MASK[4] = {0x37, 0xFA, 0x21, 0x3D};
    size_t o = 0;
    out[o++] = b0;
    uint8_t m = masked ? 0x80 : 0;
    if (len < 126) {
        out[o++] = m | (uint8_t)len;
    } else {
        out[o++] = m | 126;
        out[o++] = (uint8_t)(len >> 8);
        out[o++] = (uint8_t)len;
    }
    if (masked) {
        memcpy(out + o, MASK, 4);
        o += 4;
    }
    for (size_t i = 0; i < len; i++) {
        out[o++] = (uint8_t)text[i] ^ (masked ? MASK[i & 3] : 0);
    }
    return o;
}

static void test_accept_key(void)
{
    char out[WS_ACCEPT_MAX];
    ws_accept_key("dGhlIHNhbXBsZSBub25jZQ==", out);   /* the example in RFC 6455 section 1.3 */
    assert(strcmp(out, "s3pPLMBiTxaQ9kYGzzhZRbK+xOo=") == 0);
    ws_accept_key("x3JJHMbDL1EzLkh9GBhXDw==", out);   /* and the one in the Wikipedia article */
    assert(strcmp(out, "HSmrc0sMlYUkAGmm5OPpG2HaGWk=") == 0);
}

static void test_read_text(void)
{
    uint8_t in[300], payload[256];
    ws_frame_t f;
    size_t n = client_frame(0x81, "{\"t\":\"ping\"}", 12, in, true);
    assert(ws_read_frame(in, n, 256, &f, payload) == WS_FRAME);
    assert(f.opcode == WS_OP_TEXT && f.fin && f.len == 12 && f.consumed == n);
    assert(memcmp(payload, "{\"t\":\"ping\"}", 12) == 0);

    /* Incomplete input needs more, at every cut. */
    for (size_t cut = 0; cut < n; cut++) {
        assert(ws_read_frame(in, cut, 256, &f, payload) == WS_NEED_MORE);
    }
    /* Two frames back to back: the first one's size is reported. */
    n += client_frame(0x81, "{}", 2, in + n, true);
    assert(ws_read_frame(in, n, 256, &f, payload) == WS_FRAME && f.consumed < n);
}

static void test_read_long(void)
{
    char text[200];
    memset(text, 'a', sizeof text);
    uint8_t in[300], payload[256];
    ws_frame_t f;
    size_t n = client_frame(0x81, text, sizeof text, in, true);   /* the 16-bit length form */
    assert(ws_read_frame(in, n, 256, &f, payload) == WS_FRAME && f.len == 200 && memcmp(payload, text, 200) == 0);
    assert(ws_read_frame(in, n, 100, &f, payload) == WS_TOO_BIG);
}

static void test_read_rejects(void)
{
    uint8_t in[64], payload[64];
    ws_frame_t f;
    size_t n = client_frame(0x81, "hi", 2, in, false);   /* a client must mask */
    assert(ws_read_frame(in, n, 64, &f, payload) == WS_BAD);
    n = client_frame(0xC1, "hi", 2, in, true);            /* reserved bit */
    assert(ws_read_frame(in, n, 64, &f, payload) == WS_BAD);
    n = client_frame(0x09, "hi", 2, in, true);            /* a ping that is not final */
    assert(ws_read_frame(in, n, 64, &f, payload) == WS_BAD);
    n = client_frame(0x89, "hi", 2, in, true);            /* a final ping is fine */
    assert(ws_read_frame(in, n, 64, &f, payload) == WS_FRAME && f.opcode == WS_OP_PING);
    n = client_frame(0x01, "hi", 2, in, true);            /* a fragment is reported as one, the caller decides */
    assert(ws_read_frame(in, n, 64, &f, payload) == WS_FRAME && !f.fin);
}

static void test_write(void)
{
    uint8_t out[300];
    size_t n = ws_write_frame(WS_OP_TEXT, "hello", 5, out, sizeof out);
    assert(n == 7 && out[0] == 0x81 && out[1] == 5 && memcmp(out + 2, "hello", 5) == 0);
    char big[200];
    memset(big, 'b', sizeof big);
    n = ws_write_frame(WS_OP_TEXT, big, sizeof big, out, sizeof out);
    assert(n == 204 && out[1] == 126 && out[2] == 0 && out[3] == 200);
    assert(ws_write_frame(WS_OP_TEXT, big, sizeof big, out, 100) == 0);
    n = ws_write_frame(WS_OP_PONG, nullptr, 0, out, sizeof out);
    assert(n == 2 && out[0] == 0x8A && out[1] == 0);
}

int main(void)
{
    test_accept_key();
    test_read_text();
    test_read_long();
    test_read_rejects();
    test_write();
    puts("test_ws_proto: ok");
    return 0;
}
