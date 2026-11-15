#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "printer/mqtt.h"

static void test_build(void)
{
    uint8_t b[64];
    static const uint8_t CONNECT[] = {0x10, 0x13, 0, 4, 'M', 'Q', 'T', 'T', 4, 0xC2, 0, 30, 0, 1, 'a', 0, 1, 'u', 0, 1, 'p'};
    size_t n = mqtt_connect(b, sizeof b, "a", "u", "p", 30);
    assert(n == sizeof CONNECT && memcmp(b, CONNECT, n) == 0);

    static const uint8_t SUB[] = {0x82, 6, 0, 1, 0, 1, 't', 0};
    n = mqtt_subscribe(b, sizeof b, 1, "t");
    assert(n == sizeof SUB && memcmp(b, SUB, n) == 0);

    static const uint8_t PUB[] = {0x30, 5, 0, 1, 't', 'h', 'i'};
    n = mqtt_publish(b, sizeof b, "t", "hi", 2);
    assert(n == sizeof PUB && memcmp(b, PUB, n) == 0);

    n = mqtt_pingreq(b, sizeof b);
    assert(n == 2 && b[0] == 0xC0 && b[1] == 0);
    n = mqtt_disconnect(b, sizeof b);
    assert(n == 2 && b[0] == 0xE0 && b[1] == 0);

    /* too small a buffer is refused, never overrun */
    assert(mqtt_connect(b, 10, "a", "u", "p", 30) == 0);
    assert(mqtt_publish(b, 6, "t", "hi", 2) == 0);
    assert(mqtt_subscribe(b, 4, 1, "t") == 0);
    assert(mqtt_pingreq(b, 1) == 0);
}

static void test_long_publish(void)
{
    static uint8_t b[400], payload[300];
    for (size_t i = 0; i < sizeof payload; i++) {
        payload[i] = (uint8_t)i;
    }
    size_t n = mqtt_publish(b, sizeof b, "topic", payload, sizeof payload);
    assert(n == 1 + 2 + 2 + 5 + 300 && b[0] == 0x30);   /* a remaining length of 307 takes two bytes */
    mqtt_pkt_t p = mqtt_next(b, n, 1000);
    assert(p.type == MQTT_PUBLISH && p.used == n);
    assert(p.topic_len == 5 && memcmp(p.topic, "topic", 5) == 0);
    assert(p.payload_len == 300 && memcmp(p.payload, payload, 300) == 0);
}

static void test_parse(void)
{
    static const uint8_t CONNACK[] = {0x20, 2, 0, 5};
    mqtt_pkt_t p = mqtt_next(CONNACK, sizeof CONNACK, 100);
    assert(p.type == MQTT_CONNACK && p.rc == 5 && p.used == 4);

    static const uint8_t SUBACK[] = {0x90, 3, 0, 7, 0};
    p = mqtt_next(SUBACK, sizeof SUBACK, 100);
    assert(p.type == MQTT_SUBACK && p.id == 7 && p.rc == 0);

    static const uint8_t PONG[] = {0xD0, 0};
    p = mqtt_next(PONG, sizeof PONG, 100);
    assert(p.type == MQTT_PINGRESP && p.used == 2);

    static const uint8_t OTHER[] = {0x40, 2, 0, 1};   /* PUBACK: not used */
    p = mqtt_next(OTHER, sizeof OTHER, 100);
    assert(p.type == MQTT_OTHER && p.used == 4);

    /* a packet that has not fully arrived consumes nothing, at every cut */
    static const uint8_t PUB[] = {0x30, 5, 0, 1, 't', 'h', 'i'};
    for (size_t cut = 0; cut < sizeof PUB; cut++) {
        p = mqtt_next(PUB, cut, 100);
        assert(p.type == MQTT_NEED_MORE && p.used == 0);
    }
    p = mqtt_next(PUB, sizeof PUB, 100);
    assert(p.type == MQTT_PUBLISH && p.payload_len == 2 && memcmp(p.payload, "hi", 2) == 0);

    /* two packets back to back: the first is reported alone */
    uint8_t two[sizeof CONNACK + sizeof PONG];
    memcpy(two, CONNACK, sizeof CONNACK);
    memcpy(two + sizeof CONNACK, PONG, sizeof PONG);
    p = mqtt_next(two, sizeof two, 100);
    assert(p.type == MQTT_CONNACK && p.used == sizeof CONNACK);

    /* a QoS 1 publish carries an id after the topic */
    static const uint8_t PUB1[] = {0x32, 7, 0, 1, 't', 0, 9, 'h', 'i'};
    p = mqtt_next(PUB1, sizeof PUB1, 100);
    assert(p.type == MQTT_PUBLISH && p.payload_len == 2 && p.payload[0] == 'h');
}

static void test_big_and_bad(void)
{
    /* remaining length 200000: too big to keep for a limit of 1000, so the header is consumed and the body skipped */
    static const uint8_t BIG[] = {0x30, 0xC0, 0x9A, 0x0C, 0, 1};
    mqtt_pkt_t p = mqtt_next(BIG, sizeof BIG, 1000);
    assert(p.type == MQTT_SKIP && p.used == 4 && p.skip == 200000);
    /* the length itself cut in the middle */
    p = mqtt_next(BIG, 3, 1000);
    assert(p.type == MQTT_NEED_MORE);
    /* a length of five bytes is not MQTT */
    static const uint8_t LONG[] = {0x30, 0x80, 0x80, 0x80, 0x80, 0x01};
    p = mqtt_next(LONG, sizeof LONG, 1000);
    assert(p.type == MQTT_BAD);
    /* a topic that runs past the packet */
    static const uint8_t BADPUB[] = {0x30, 3, 0, 9, 't'};
    p = mqtt_next(BADPUB, sizeof BADPUB, 1000);
    assert(p.type == MQTT_BAD);
    static const uint8_t BADACK[] = {0x20, 3, 0, 0, 0};
    p = mqtt_next(BADACK, sizeof BADACK, 1000);
    assert(p.type == MQTT_BAD);
}

int main(void)
{
    test_build();
    test_long_publish();
    test_parse();
    test_big_and_bad();
    printf("test_mqtt OK\n");
    return 0;
}
