/* The small part of MQTT 3.1.1 the printer link needs: build CONNECT, SUBSCRIBE, PUBLISH and PINGREQ, and cut the
 * incoming byte stream into packets. Everything is QoS 0. Pure C, no platform headers; the connection itself is hal_tls_t. */
#ifndef MQTT_H
#define MQTT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum : uint8_t {
    MQTT_NEED_MORE,   /* the packet is not complete yet; nothing was consumed */
    MQTT_CONNACK,     /* `rc`: 0 accepted, 4 bad user name or password, 5 not authorised */
    MQTT_SUBACK,      /* `id`, `rc` (0..2 granted, 0x80 refused) */
    MQTT_PUBLISH,     /* `topic`, `payload` (both point into the buffer) */
    MQTT_PINGRESP,
    MQTT_OTHER,       /* a packet this client does not use; skipped */
    MQTT_SKIP,        /* a packet too big to keep: drop `used` bytes (its header) and then `skip` more as they arrive */
    MQTT_BAD          /* not MQTT: the connection should be dropped */
} mqtt_type_t;

typedef struct {
    mqtt_type_t    type;
    size_t         used;          /* bytes of the buffer this packet takes (for MQTT_SKIP: the header only) */
    size_t         skip;          /* MQTT_SKIP: body bytes still to drop after the header */
    uint8_t        rc;
    uint16_t       id;
    const char    *topic;
    size_t         topic_len;
    const uint8_t *payload;
    size_t         payload_len;
} mqtt_pkt_t;

/* Each builder returns the packet length, or 0 when `cap` is too small or an argument is too long. */
size_t mqtt_connect(uint8_t *buf, size_t cap, const char *client_id, const char *user, const char *pass, uint16_t keepalive_s);
size_t mqtt_subscribe(uint8_t *buf, size_t cap, uint16_t id, const char *topic);
size_t mqtt_publish(uint8_t *buf, size_t cap, const char *topic, const void *payload, size_t payload_len);
size_t mqtt_pingreq(uint8_t *buf, size_t cap);
size_t mqtt_disconnect(uint8_t *buf, size_t cap);

/* Looks at the first packet in `buf[0..len)`. A packet whose body is longer than `max_body` comes back as MQTT_SKIP so a
 * large message cannot fill the buffer. */
mqtt_pkt_t mqtt_next(const uint8_t *buf, size_t len, size_t max_body);

#ifdef __cplusplus
}
#endif
#endif
