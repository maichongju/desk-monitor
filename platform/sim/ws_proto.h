/* The WebSocket protocol (RFC 6455) pieces the simulator's server needs, as pure functions with no sockets so
 * they are tested on their own: the handshake key and the frame reader and writer. Server side only: it reads
 * masked client frames and writes unmasked ones. The board's esp_http_server does all of this itself. */
#ifndef WS_PROTO_H
#define WS_PROTO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

constexpr uint8_t WS_OP_CONT = 0x0;
constexpr uint8_t WS_OP_TEXT = 0x1;
constexpr uint8_t WS_OP_BINARY = 0x2;
constexpr uint8_t WS_OP_CLOSE = 0x8;
constexpr uint8_t WS_OP_PING = 0x9;
constexpr uint8_t WS_OP_PONG = 0xA;

constexpr size_t WS_ACCEPT_MAX = 29;   /* the Sec-WebSocket-Accept text and its terminator */
constexpr size_t WS_HEADER_MAX = 10;   /* the longest server frame header */

/* The Sec-WebSocket-Accept value for a client's Sec-WebSocket-Key: base64(sha1(key + the protocol's GUID)). */
void ws_accept_key(const char *client_key, char out[WS_ACCEPT_MAX]);

typedef enum : uint8_t {
    WS_NEED_MORE,   /* the frame is not complete yet */
    WS_FRAME,       /* one frame was read */
    WS_TOO_BIG,     /* its payload is over the limit */
    WS_BAD          /* not a valid client frame (not masked, reserved bits, a control frame that is too long) */
} ws_status_t;

typedef struct {
    uint8_t opcode;
    bool    fin;
    size_t  len;        /* payload length */
    size_t  consumed;   /* bytes of the input this frame took, header and payload */
} ws_frame_t;

/* Reads the first frame of `in`. On WS_FRAME the unmasked payload is in `payload` (at least `max_payload`
 * bytes). Nothing is written on any other result. */
ws_status_t ws_read_frame(const uint8_t *in, size_t in_len, size_t max_payload, ws_frame_t *f, uint8_t *payload);

/* Writes one unmasked final frame into `out` (header plus payload) and returns its size, or 0 when `cap` is
 * too small. */
size_t ws_write_frame(uint8_t opcode, const void *payload, size_t len, uint8_t *out, size_t cap);

#ifdef __cplusplus
}
#endif
#endif
