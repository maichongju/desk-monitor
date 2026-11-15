#include "printer/mqtt.h"

#include <string.h>

/* ---- building ---- */

typedef struct {
    uint8_t *buf;
    size_t   cap, len;
    bool     ok;
} out_t;

static void put(out_t *o, const void *d, size_t n)
{
    if (!o->ok || o->len + n > o->cap) {
        o->ok = false;
        return;
    }
    memcpy(o->buf + o->len, d, n);
    o->len += n;
}

static void put_u16(out_t *o, unsigned v)
{
    uint8_t b[2] = {(uint8_t)(v >> 8), (uint8_t)v};
    put(o, b, 2);
}

static void put_str(out_t *o, const char *s)
{
    size_t n = strlen(s);
    if (n > 0xFFFF) {
        o->ok = false;
        return;
    }
    put_u16(o, (unsigned)n);
    put(o, s, n);
}

/* The packet is `first`, the remaining length, then `body`. */
static size_t finish(uint8_t *buf, size_t cap, uint8_t first, const uint8_t *body, size_t body_len)
{
    uint8_t hdr[5];
    size_t  h = 0;
    hdr[h++] = first;
    size_t rem = body_len;
    do {
        uint8_t b = rem % 128;
        rem /= 128;
        hdr[h++] = rem != 0 ? (uint8_t)(b | 0x80) : b;
    } while (rem != 0 && h < sizeof hdr);
    if (rem != 0 || h + body_len > cap) {
        return 0;
    }
    memmove(buf + h, body, body_len);   /* the body was built at the front of `buf`'s tail; see callers */
    memcpy(buf, hdr, h);
    return h + body_len;
}

/* Builds the body after a 5-byte gap, so the header can be written in front of it without a second buffer. */
#define GAP 5

static size_t build(uint8_t *buf, size_t cap, uint8_t first, out_t *o)
{
    if (!o->ok) {
        return 0;
    }
    return finish(buf, cap, first, buf + GAP, o->len);
}

size_t mqtt_connect(uint8_t *buf, size_t cap, const char *client_id, const char *user, const char *pass, uint16_t keepalive_s)
{
    if (cap < GAP) {
        return 0;
    }
    out_t o = {.buf = buf + GAP, .cap = cap - GAP, .ok = true};
    put_str(&o, "MQTT");
    uint8_t flags = 0x02;   /* clean session */
    if (user != nullptr) {
        flags |= 0x80;
    }
    if (pass != nullptr) {
        flags |= 0x40;
    }
    uint8_t lv[2] = {4, flags};
    put(&o, lv, 2);
    put_u16(&o, keepalive_s);
    put_str(&o, client_id);
    if (user != nullptr) {
        put_str(&o, user);
    }
    if (pass != nullptr) {
        put_str(&o, pass);
    }
    return build(buf, cap, 0x10, &o);
}

size_t mqtt_subscribe(uint8_t *buf, size_t cap, uint16_t id, const char *topic)
{
    if (cap < GAP) {
        return 0;
    }
    out_t o = {.buf = buf + GAP, .cap = cap - GAP, .ok = true};
    put_u16(&o, id);
    put_str(&o, topic);
    uint8_t qos = 0;
    put(&o, &qos, 1);
    return build(buf, cap, 0x82, &o);
}

size_t mqtt_publish(uint8_t *buf, size_t cap, const char *topic, const void *payload, size_t payload_len)
{
    if (cap < GAP) {
        return 0;
    }
    out_t o = {.buf = buf + GAP, .cap = cap - GAP, .ok = true};
    put_str(&o, topic);
    put(&o, payload, payload_len);
    return build(buf, cap, 0x30, &o);
}

size_t mqtt_pingreq(uint8_t *buf, size_t cap)
{
    if (cap < 2) {
        return 0;
    }
    buf[0] = 0xC0;
    buf[1] = 0;
    return 2;
}

size_t mqtt_disconnect(uint8_t *buf, size_t cap)
{
    if (cap < 2) {
        return 0;
    }
    buf[0] = 0xE0;
    buf[1] = 0;
    return 2;
}

/* ---- parsing ---- */

mqtt_pkt_t mqtt_next(const uint8_t *buf, size_t len, size_t max_body)
{
    mqtt_pkt_t p = {.type = MQTT_NEED_MORE};
    if (len < 2) {
        return p;
    }
    size_t rem = 0, mult = 1, h = 1;
    for (;;) {
        if (h >= len) {
            return p;   /* the length itself is not complete yet */
        }
        uint8_t b = buf[h++];
        rem += (size_t)(b & 0x7F) * mult;
        if ((b & 0x80) == 0) {
            break;
        }
        mult *= 128;
        if (h > 4) {
            p.type = MQTT_BAD;
            return p;
        }
    }
    if (rem > max_body) {
        p.type = MQTT_SKIP;
        p.used = h;
        p.skip = rem;
        return p;
    }
    if (len < h + rem) {
        return p;
    }
    const uint8_t *body = buf + h;
    p.used = h + rem;
    switch (buf[0] >> 4) {
    case 2:
        if (rem != 2) {
            p.type = MQTT_BAD;
            break;
        }
        p.type = MQTT_CONNACK;
        p.rc = body[1];
        break;
    case 9:
        if (rem < 3) {
            p.type = MQTT_BAD;
            break;
        }
        p.type = MQTT_SUBACK;
        p.id = (uint16_t)(body[0] << 8 | body[1]);
        p.rc = body[2];
        break;
    case 3: {
        unsigned qos = (buf[0] >> 1) & 3;
        if (rem < 2) {
            p.type = MQTT_BAD;
            break;
        }
        size_t tl = (size_t)(body[0] << 8 | body[1]);
        size_t off = 2 + tl + (qos != 0 ? 2 : 0);   /* a QoS 1 or 2 packet carries an id after the topic */
        if (off > rem) {
            p.type = MQTT_BAD;
            break;
        }
        p.type = MQTT_PUBLISH;
        p.topic = (const char *)body + 2;
        p.topic_len = tl;
        p.payload = body + off;
        p.payload_len = rem - off;
        break;
    }
    case 13:
        p.type = MQTT_PINGRESP;
        break;
    default:
        p.type = MQTT_OTHER;
        break;
    }
    return p;
}
