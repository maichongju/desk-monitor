#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "hal_sim.h"
#include "printer/mqtt.h"
#include "printer/printer_link.h"

/* An opaque token made up for the test, not a real one, and a serial that is not a real printer's. */
#define TOKEN "AQCx0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_-0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUV"
#define TOKEN2 "AQCy0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_-0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUV"
#define SERIAL "22E8AA000000001"
#define DEV1 "{\"dev_id\":\"22E8AJ000000001\",\"name\":\"P2S\",\"online\":true,\"dev_product_name\":\"P2S\"}"
#define DEV2 "{\"dev_id\":\"00M0aa000000002\",\"name\":\"Caf\xC3\xA9 X1\",\"online\":false,\"dev_product_name\":\"X1 Carbon\"}"
#define REPORT_TOPIC "device/" SERIAL "/report"
#define REQUEST_TOPIC "device/" SERIAL "/request"

/* ---- the fake network ---- */

static struct {
    /* HTTP */
    int  http_calls, bind_calls;
    int  devices;              /* printers on the account: 0, 1 or 2 */
    int  http_status;          /* 200, or what the account service answers */
    bool http_fails;           /* no answer at all */
    char http_url[160];
    bool http_has_bearer;
    void (*during_http)(void);   /* what the owner does while a request is out ... */
    int  during_call;            /* ... during this call (1 is the first) */
    void (*during_open)(void);
    /* TLS */
    int      opens, closes;
    bool     open_fails;
    char     host[48];
    uint8_t  sent[4096];
    size_t   sent_len;
    uint8_t  inbox[80 * 1024];
    size_t   in_len, in_pos;
    bool     peer_closed;
} net;

static hal_http_result_t fake_get(void *ctx, const hal_http_req_t *req, hal_http_sink_t sink, void *user)
{
    (void)ctx;
    net.http_calls++;
    if (net.during_http != nullptr && net.http_calls == net.during_call) {
        net.during_http();
    }
    snprintf(net.http_url, sizeof net.http_url, "%s", req->url);
    net.http_has_bearer = false;
    for (const char *const *h = req->headers; h != nullptr && *h != nullptr; h++) {
        net.http_has_bearer |= strncmp(*h, "Authorization: Bearer AQC", 25) == 0;
        assert(strstr(*h, "Mozilla") == nullptr);   /* an honest client name */
    }
    if (net.http_fails) {
        return (hal_http_result_t){.err = HAL_HTTP_ERR_NETWORK};
    }
    if (net.http_status != 200) {
        return (hal_http_result_t){.err = HAL_HTTP_ERR_STATUS, .status = net.http_status};
    }
    if (strstr(req->url, "/user/bind") != nullptr) {
        net.bind_calls++;
        static const char NONE[] = "{\"message\":\"success\",\"devices\":[]}";
        static const char ONE[] = "{\"message\":\"success\",\"devices\":[" DEV1 "]}";
        static const char TWO[] = "{\"message\":\"success\",\"devices\":[" DEV1 "," DEV2 "]}";
        const char *b = net.devices == 0 ? NONE : net.devices == 1 ? ONE : TWO;
        (void)sink(user, b, strlen(b));
        return (hal_http_result_t){.err = HAL_HTTP_OK, .status = 200};
    }
    static const char BODY[] = "{\"uid\":4455667788,\"name\":\"someone\"}";
    (void)sink(user, BODY, strlen(BODY));
    return (hal_http_result_t){.err = HAL_HTTP_OK, .status = 200};
}

static bool fake_open(void *ctx, const char *host, uint16_t port, uint32_t timeout_ms)
{
    (void)ctx;
    (void)timeout_ms;
    assert(port == 8883);
    snprintf(net.host, sizeof net.host, "%s", host);
    net.opens++;
    net.sent_len = 0;
    net.in_len = net.in_pos = 0;
    net.peer_closed = false;
    if (net.during_open != nullptr) {
        net.during_open();
    }
    return !net.open_fails;
}

static int fake_recv(void *ctx, void *buf, size_t cap, uint32_t wait_ms)
{
    (void)ctx;
    (void)wait_ms;
    size_t left = net.in_len - net.in_pos;
    if (left == 0) {
        return net.peer_closed ? -1 : 0;
    }
    size_t n = left < cap ? left : cap;
    memcpy(buf, net.inbox + net.in_pos, n);
    net.in_pos += n;
    return (int)n;
}

static bool fake_send(void *ctx, const void *buf, size_t len)
{
    (void)ctx;
    assert(net.sent_len + len <= sizeof net.sent);
    memcpy(net.sent + net.sent_len, buf, len);
    net.sent_len += len;
    return true;
}

static void fake_close(void *ctx)
{
    (void)ctx;
    net.closes++;
}

static uint32_t fake_now;
static uint32_t clk_now(void *ctx)
{
    (void)ctx;
    return fake_now;
}
static int64_t clk_unix(void *ctx)
{
    (void)ctx;
    return 1'700'000'000;
}

static const hal_clock_t clock_ = {.now_ms = clk_now, .unix_s = clk_unix};
static const hal_http_t  http_ = {.get = fake_get};
static const hal_tls_t   tls_ = {.open = fake_open, .recv = fake_recv, .send = fake_send, .close = fake_close};

static hal_sim_kv_t kv;
static store_t      store;
static printer_rec_t body;
static printer_link_rec_t link_body;
static printer_link_t link_;

/* ---- helpers ---- */

static void feed(const uint8_t *d, size_t n)
{
    assert(net.in_len + n <= sizeof net.inbox);
    memcpy(net.inbox + net.in_len, d, n);
    net.in_len += n;
}

static void feed_connack(uint8_t rc)
{
    const uint8_t p[] = {0x20, 2, 0, rc};
    feed(p, sizeof p);
}

static void feed_suback(void)
{
    const uint8_t p[] = {0x90, 3, 0, 1, 0};
    feed(p, sizeof p);
}

static size_t publish_packet(uint8_t *out, size_t cap, const char *topic, const char *payload, size_t len)
{
    return mqtt_publish(out, cap, topic, payload, len);
}

static void feed_report(const char *topic, const char *json)
{
    static uint8_t b[4096];
    size_t n = publish_packet(b, sizeof b, topic, json, strlen(json));
    assert(n > 0);
    feed(b, n);
}

static bool contains(const char *needle)
{
    size_t m = strlen(needle);
    for (size_t i = 0; i + m <= net.sent_len; i++) {
        if (memcmp(net.sent + i, needle, m) == 0) {
            return true;
        }
    }
    return false;
}

static void reset_with(const char *token, const char *serial)
{
    memset(&net, 0, sizeof net);
    net.http_status = 200;
    fake_now = 1'000;
    hal_sim_kv_open(&kv, nullptr);
    printer_creds_forget(&kv.kv);
    if (token != nullptr) {
        printer_creds_t c;
        assert(printer_creds_make(&c, token, serial, PRINTER_REGION_GLOBAL) == PRINTER_CREDS_OK);
        assert(printer_creds_save(&kv.kv, &c));
    }
    store_init(&store, nullptr);
    assert(store_bind(&store, STORE_PRINTER, &body, sizeof body, PRINTER_MAX_AGE_MS));
    assert(store_bind(&store, STORE_PRINTER_LINK, &link_body, sizeof link_body, 86'400'000));
    printer_link_init(&link_, &(printer_link_cfg_t){.http = &http_, .tls = &tls_, .clock = &clock_, .kv = &kv.kv, .store = &store});
}

static void reset(const char *token)
{
    reset_with(token, SERIAL);
    net.devices = 1;
}

static bool read_link(printer_link_rec_t *r)
{
    return store_read(&store, STORE_PRINTER_LINK, r, sizeof *r, fake_now, nullptr);
}

/* Gets a link to ONLINE: connect, CONNACK, SUBACK. */
static void bring_online(void)
{
    assert(net_succeeded(printer_link_run(&link_)));
    assert(printer_link_state(&link_) == PRINTER_LINK_CONNECTING);
    feed_connack(0);
    assert(net_succeeded(printer_link_run(&link_)));
    feed_suback();
    assert(net_succeeded(printer_link_run(&link_)));
    assert(printer_link_state(&link_) == PRINTER_LINK_ONLINE);
}

static bool read_rec(printer_rec_t *r)
{
    return store_read(&store, STORE_PRINTER, r, sizeof *r, fake_now, nullptr);
}

/* ---- tests ---- */

static void test_user_from_profile(void)
{
    char u[PRINTER_USER_MAX];
    assert(printer_link_user_from_profile("{\"uid\":4455667788}", 18, u) && strcmp(u, "u_4455667788") == 0);
    assert(printer_link_user_from_profile("{\"uid\":\"123\"}", 13, u) && strcmp(u, "u_123") == 0);
    assert(!printer_link_user_from_profile("{\"name\":\"x\"}", 12, u));
    assert(!printer_link_user_from_profile("{\"uid\":\"12 3\"}", 14, u));   /* odd characters make no user name */
    assert(!printer_link_user_from_profile("{\"uid\":-5}", 10, u));
    assert(!printer_link_user_from_profile("[]", 2, u));
}

static void test_no_printer(void)
{
    reset(nullptr);
    assert(net_succeeded(printer_link_run(&link_)));
    assert(printer_link_state(&link_) == PRINTER_LINK_OFF);
    assert(net.opens == 0 && net.http_calls == 0);
    printer_link_rec_t r;
    assert(read_link(&r) && r.state == PRINTER_LINK_OFF && r.count == 0);   /* said, so the page offers the setup */
}

static void test_connect_flow(void)
{
    reset(TOKEN);
    assert(net_succeeded(printer_link_run(&link_)));   /* asks for the account number, then connects */
    assert(net.http_calls == 1 && net.http_has_bearer);
    assert(strstr(net.http_url, "https://api.bambulab.com/v1/design-user-service/my/preference") == net.http_url);
    assert(net.opens == 1 && strcmp(net.host, "us.mqtt.bambulab.com") == 0);
    assert(printer_link_state(&link_) == PRINTER_LINK_CONNECTING);
    assert(net.sent[0] == 0x10 && contains("u_4455667788") && contains(TOKEN));   /* the broker's login */

    printer_creds_t c;
    printer_creds_load(&kv.kv, &c);
    assert(c.set && strcmp(c.user, "u_4455667788") == 0);   /* kept: the next start does not ask again */

    size_t before = net.sent_len;
    feed_connack(0);
    assert(net_succeeded(printer_link_run(&link_)));
    assert(net.sent_len > before && net.sent[before] == 0x82 && contains(REPORT_TOPIC));   /* SUBSCRIBE */
    assert(printer_link_state(&link_) == PRINTER_LINK_CONNECTING);

    before = net.sent_len;
    feed_suback();
    assert(net_succeeded(printer_link_run(&link_)));
    assert(printer_link_state(&link_) == PRINTER_LINK_ONLINE);
    assert(net.sent[before] == 0x30 && contains(REQUEST_TOPIC) && contains("pushall"));

    /* the second start has the account number already */
    reset(nullptr);
    {
        printer_creds_t d;
        assert(printer_creds_make(&d, TOKEN, SERIAL, PRINTER_REGION_GLOBAL) == PRINTER_CREDS_OK);
        snprintf(d.user, sizeof d.user, "u_99");
        assert(printer_creds_save(&kv.kv, &d));
    }
    assert(net_succeeded(printer_link_run(&link_)));
    assert(net.http_calls == 0 && net.opens == 1 && contains("u_99"));
}

static void test_reports(void)
{
    reset(TOKEN);
    bring_online();

    feed_report(REPORT_TOPIC, "{\"print\":{\"gcode_state\":\"RUNNING\",\"mc_percent\":42,\"layer_num\":7}}");
    assert(net_succeeded(printer_link_run(&link_)));
    printer_rec_t r;
    assert(read_rec(&r) && r.state == PRINTER_RUNNING && r.percent == 42 && r.layer == 7);

    /* a later report carries only what changed */
    feed_report(REPORT_TOPIC, "{\"print\":{\"mc_percent\":43}}");
    assert(net_succeeded(printer_link_run(&link_)));
    assert(read_rec(&r) && r.state == PRINTER_RUNNING && r.percent == 43 && r.layer == 7);

    /* another topic, an info message and broken JSON change nothing */
    feed_report("device/OTHERSERIAL000/report", "{\"print\":{\"mc_percent\":99}}");
    feed_report(REPORT_TOPIC, "{\"info\":{\"command\":\"get_version\"}}");
    feed_report(REPORT_TOPIC, "not json");
    assert(net_succeeded(printer_link_run(&link_)));
    assert(read_rec(&r) && r.percent == 43);

    /* a report cut in two by the network */
    static uint8_t b[512];
    size_t n = publish_packet(b, sizeof b, REPORT_TOPIC, "{\"print\":{\"mc_percent\":44}}", 27);
    feed(b, 20);
    assert(net_succeeded(printer_link_run(&link_)));
    assert(read_rec(&r) && r.percent == 43);
    feed(b + 20, n - 20);
    assert(net_succeeded(printer_link_run(&link_)));
    assert(read_rec(&r) && r.percent == 44);
}

static void test_big_message_is_skipped(void)
{
    reset(TOKEN);
    bring_online();
    /* a message of 40000 bytes does not fit the buffer: it is dropped and the next one still works */
    static uint8_t big[40'100];
    big[0] = 0x30;
    size_t rem = 40'000;
    big[1] = (uint8_t)(rem % 128 | 0x80);
    big[2] = (uint8_t)(rem / 128 % 128 | 0x80);
    big[3] = (uint8_t)(rem / 16384);
    memset(big + 4, 'x', rem);
    feed(big, 4 + rem);
    feed_report(REPORT_TOPIC, "{\"print\":{\"mc_percent\":61}}");
    for (int i = 0; i < 4; i++) {
        assert(net_succeeded(printer_link_run(&link_)));
    }
    printer_rec_t r;
    assert(read_rec(&r) && r.percent == 61);
    assert(printer_link_state(&link_) == PRINTER_LINK_ONLINE);
}

static void test_keeping_alive(void)
{
    reset(TOKEN);
    bring_online();
    size_t before = net.sent_len;
    fake_now += 14'000;
    assert(net_succeeded(printer_link_run(&link_)));
    assert(net.sent_len == before);                       /* nothing yet */
    fake_now += 2'000;                                    /* 16 s since anything was sent: a ping */
    assert(net_succeeded(printer_link_run(&link_)));
    assert(net.sent_len == before + 2 && net.sent[before] == 0xC0);

    /* a full report is asked for again every 45 s */
    before = net.sent_len;
    const uint8_t pong[] = {0xD0, 0};
    for (int i = 0; i < 4; i++) {
        feed(pong, sizeof pong);
        fake_now += 10'000;
        assert(net_succeeded(printer_link_run(&link_)));
    }
    assert(contains("pushall") && net.sent_len > before);
    assert(printer_link_state(&link_) == PRINTER_LINK_ONLINE);
}

static void test_drops(void)
{
    /* silence */
    reset(TOKEN);
    bring_online();
    fake_now += PRINTER_LINK_SILENCE_MS + 1;
    assert(!net_succeeded(printer_link_run(&link_)));
    assert(printer_link_state(&link_) == PRINTER_LINK_DOWN && net.closes >= 1);
    int opens = net.opens;
    assert(net_succeeded(printer_link_run(&link_)));   /* the scheduler's back-off has passed: connects again */
    assert(net.opens == opens + 1 && printer_link_state(&link_) == PRINTER_LINK_CONNECTING);

    /* the peer closes */
    reset(TOKEN);
    bring_online();
    net.peer_closed = true;
    assert(!net_succeeded(printer_link_run(&link_)));
    assert(printer_link_state(&link_) == PRINTER_LINK_DOWN);

    /* no answer to CONNECT */
    reset(TOKEN);
    assert(net_succeeded(printer_link_run(&link_)));
    fake_now += PRINTER_LINK_CONNECT_MS + 1;
    assert(!net_succeeded(printer_link_run(&link_)));
    assert(printer_link_state(&link_) == PRINTER_LINK_DOWN);

    /* the broker cannot be reached, or the account number cannot be read */
    reset(TOKEN);
    net.open_fails = true;
    assert(net_succeeded(printer_link_run(&link_)));   /* true: the link waits and tries again by itself */
    assert(printer_link_state(&link_) == PRINTER_LINK_UNREACHABLE);
    reset(TOKEN);
    net.http_fails = true;
    assert(net_succeeded(printer_link_run(&link_)));
    assert(net.opens == 0 && printer_link_state(&link_) == PRINTER_LINK_UNREACHABLE);

    /* garbage instead of MQTT */
    reset(TOKEN);
    assert(net_succeeded(printer_link_run(&link_)));
    const uint8_t junk[] = {0x30, 0x80, 0x80, 0x80, 0x80, 0x01};
    feed(junk, sizeof junk);
    assert(!net_succeeded(printer_link_run(&link_)));
    assert(printer_link_state(&link_) == PRINTER_LINK_DOWN);

    /* the subscription is refused */
    reset(TOKEN);
    assert(net_succeeded(printer_link_run(&link_)));
    feed_connack(0);
    assert(net_succeeded(printer_link_run(&link_)));
    const uint8_t nosub[] = {0x90, 3, 0, 1, 0x80};
    feed(nosub, sizeof nosub);
    assert(!net_succeeded(printer_link_run(&link_)));
}

static void test_refused(void)
{
    /* the broker says the token is bad: no retry with the same token */
    reset(TOKEN);
    assert(net_succeeded(printer_link_run(&link_)));
    feed_connack(5);
    assert(net_succeeded(printer_link_run(&link_)));   /* true: nothing for the scheduler to back off */
    assert(printer_link_state(&link_) == PRINTER_LINK_REFUSED);
    int opens = net.opens;
    for (int i = 0; i < 5; i++) {
        fake_now += 1'000;
        assert(net_succeeded(printer_link_run(&link_)));
    }
    assert(net.opens == opens && printer_link_state(&link_) == PRINTER_LINK_REFUSED);

    /* a different token is tried at once */
    {
        printer_creds_t c;
        assert(printer_creds_make(&c, TOKEN2, SERIAL, PRINTER_REGION_GLOBAL) == PRINTER_CREDS_OK);
        assert(printer_creds_save(&kv.kv, &c));
    }
    assert(net_succeeded(printer_link_run(&link_)));
    assert(net.opens == opens + 1 && printer_link_state(&link_) == PRINTER_LINK_CONNECTING);

    /* the account service refuses it */
    reset(TOKEN);
    net.http_status = 401;
    assert(net_succeeded(printer_link_run(&link_)));
    assert(printer_link_state(&link_) == PRINTER_LINK_REFUSED && net.opens == 0);
    assert(net_succeeded(printer_link_run(&link_)));
    assert(net.http_calls == 1);   /* not asked again */

    /* an expired token is not even sent: the JWT below expired in 2023 */
    reset(nullptr);
    {
        static const char OLD[] = "eyJhbGciOiJSUzI1NiJ9.eyJ1aWQiOiI1IiwiZXhwIjoxNjcwMDAwMDAwfQ.AAECAwQFBgcICQoLDA0ODxAREhMUFRYXGBkaGxwdHh8gISIjJCUmJygpKissLS4vMDEyMzQ1Njc4OTo7PD0-P0BBQkNERUZHSElKS0xNTk9QUVJTVFVWV1hZWltcXV5f";
        printer_creds_t c;
        assert(printer_creds_make(&c, OLD, SERIAL, PRINTER_REGION_GLOBAL) == PRINTER_CREDS_OK && c.expires == 1'670'000'000u);
        assert(printer_creds_save(&kv.kv, &c));
    }
    assert(net_succeeded(printer_link_run(&link_)));
    assert(printer_link_state(&link_) == PRINTER_LINK_REFUSED && net.opens == 0 && net.http_calls == 0);
}

static void test_forget_and_region(void)
{
    reset(TOKEN);
    bring_online();
    printer_creds_forget(&kv.kv);
    net.peer_closed = true;
    assert(net_succeeded(printer_link_run(&link_)));           /* the removal wins over the drop: nothing to back off */
    assert(printer_link_state(&link_) == PRINTER_LINK_OFF);

    reset(nullptr);
    printer_creds_t c;
    assert(printer_creds_make(&c, TOKEN, SERIAL, PRINTER_REGION_CN) == PRINTER_CREDS_OK);
    assert(printer_creds_save(&kv.kv, &c));
    assert(net_succeeded(printer_link_run(&link_)));
    assert(strcmp(net.host, "cn.mqtt.bambulab.com") == 0 && strstr(net.http_url, "api.bambulab.cn") != nullptr);
}


static void remove_printer(void)
{
    printer_creds_forget(&kv.kv);
}

static void save_other_token(void)
{
    printer_creds_t c;
    assert(printer_creds_make(&c, TOKEN2, "", PRINTER_REGION_GLOBAL) == PRINTER_CREDS_OK);
    assert(printer_creds_save(&kv.kv, &c));
}

static void test_removed_while_connected(void)
{
    printer_link_rec_t r;
    for (int online = 0; online < 2; online++) {
        reset(TOKEN);
        if (online) {
            bring_online();
        } else {
            assert(net_succeeded(printer_link_run(&link_)));
            assert(printer_link_state(&link_) == PRINTER_LINK_CONNECTING);
        }
        int closes = net.closes;
        remove_printer();
        assert(net_succeeded(printer_link_run(&link_)));
        assert(printer_link_state(&link_) == PRINTER_LINK_OFF && net.closes == closes + 1);
        assert(read_link(&r) && r.state == PRINTER_LINK_OFF && r.count == 0);
    }

    /* another token saved while connected: the link signs in again with it */
    reset(TOKEN);
    bring_online();
    int closes = net.closes, opens = net.opens;
    save_other_token();
    assert(net_succeeded(printer_link_run(&link_)));
    assert(net.closes == closes + 1 && net.opens == opens + 1 && contains(TOKEN2));
    assert(printer_link_state(&link_) == PRINTER_LINK_CONNECTING);
}

/* The owner acts while the link waits for Bambu: the copy it holds is out of date and must not come back. */
static void test_stale_token_is_not_saved_back(void)
{
    printer_creds_t c;
    for (int call = 1; call <= 2; call++) {   /* during the account request, then during the device list */
        reset_with(TOKEN, "");
        net.devices = 1;
        net.during_http = remove_printer;
        net.during_call = call;
        assert(net_succeeded(printer_link_run(&link_)));
        printer_creds_load(&kv.kv, &c);
        assert(!c.set && net.opens == 0);
        assert(net_succeeded(printer_link_run(&link_)));
        assert(printer_link_state(&link_) == PRINTER_LINK_OFF);

        reset_with(TOKEN, "");
        net.devices = 1;
        net.during_http = save_other_token;
        net.during_call = call;
        assert(net_succeeded(printer_link_run(&link_)));
        printer_creds_load(&kv.kv, &c);
        assert(c.set && strcmp(c.token, TOKEN2) == 0 && c.user[0] == '\0' && c.serial[0] == '\0');
        assert(net.opens == 0);
        net.during_http = nullptr;
        assert(net_succeeded(printer_link_run(&link_)));
        assert(contains(TOKEN2) && !contains(TOKEN));
    }

    /* during the connection set-up: no sign-in is sent */
    reset(TOKEN);
    net.during_open = remove_printer;
    assert(net_succeeded(printer_link_run(&link_)));
    assert(net.sent_len == 0 && net.closes >= 1);
    assert(net_succeeded(printer_link_run(&link_)));
    assert(printer_link_state(&link_) == PRINTER_LINK_OFF);
}

static void test_bind_parse(void)
{
    printer_device_t d[4];
    static const char J[] = "{\"message\":\"success\",\"devices\":[" DEV1 "," DEV2 ","
        "{\"dev_id\":\"SHORT\",\"name\":\"bad\"},{\"dev_id\":\"22E8AJ00000000!\",\"name\":\"odd\"},"
        "{\"dev_id\":\"01s00a000000003\",\"online\":true}]}";
    size_t n = printer_link_devices_from_bind(J, sizeof J - 1, d, 4);
    assert(n == 3);   /* the two with a bad serial are left out */
    assert(strcmp(d[0].serial, "22E8AJ000000001") == 0 && strcmp(d[0].name, "P2S") == 0 && strcmp(d[0].model, "P2S") == 0 && d[0].online);
    assert(strcmp(d[1].serial, "00M0AA000000002") == 0 && !d[1].online && strcmp(d[1].model, "X1 Carbon") == 0);
    assert(strcmp(d[1].name, "Caf?? X1") == 0);   /* the fonts have no more than ASCII */
    assert(strcmp(d[2].name, "") == 0 || d[2].name[0] == '\0');   /* no name and no model: nothing to show */
    assert(printer_link_devices_from_bind(J, sizeof J - 1, d, 2) == 2);   /* never more than asked for */
    assert(printer_link_devices_from_bind("{}", 2, d, 4) == 0);
    assert(printer_link_devices_from_bind("nonsense", 8, d, 4) == 0);
}

static void test_finds_the_printer(void)
{
    /* only the token was saved; the account has one printer, which is taken without asking */
    reset_with(TOKEN, "");
    net.devices = 1;
    assert(net_succeeded(printer_link_run(&link_)));
    assert(net.http_calls == 2 && net.bind_calls == 1 && strstr(net.http_url, "/user/bind") != nullptr);
    assert(printer_link_state(&link_) == PRINTER_LINK_CONNECTING && net.opens == 1);
    assert(contains("device/22E8AJ000000001") == false);   /* the topic comes with SUBSCRIBE, not CONNECT */
    printer_creds_t c;
    printer_creds_load(&kv.kv, &c);
    assert(strcmp(c.serial, "22E8AJ000000001") == 0 && strcmp(c.name, "P2S") == 0 && strcmp(c.user, "u_4455667788") == 0);
    feed_connack(0);
    assert(net_succeeded(printer_link_run(&link_)));
    assert(contains("device/22E8AJ000000001/report"));
    printer_link_rec_t r;
    assert(read_link(&r) && r.state == PRINTER_LINK_CONNECTING && r.count == 1);

    /* the next start knows everything and asks nothing */
    assert(net_succeeded(printer_link_run(&link_)));
    reset_with(nullptr, "");
    {
        printer_creds_t d;
        assert(printer_creds_make(&d, TOKEN, "", PRINTER_REGION_GLOBAL) == PRINTER_CREDS_OK);
        snprintf(d.user, sizeof d.user, "u_99");
        snprintf(d.serial, sizeof d.serial, "22E8AJ000000001");
        assert(printer_creds_save(&kv.kv, &d));
    }
    assert(net_succeeded(printer_link_run(&link_)));
    assert(net.http_calls == 0 && net.opens == 1);
}

static void test_several_printers(void)
{
    reset_with(TOKEN, "");
    net.devices = 2;
    assert(net_succeeded(printer_link_run(&link_)));
    assert(printer_link_state(&link_) == PRINTER_LINK_CHOOSE && net.opens == 0);
    printer_link_rec_t r;
    assert(read_link(&r) && r.state == PRINTER_LINK_CHOOSE && r.count == 2);
    assert(strcmp(r.dev[0].name, "P2S") == 0 && r.dev[0].online && strcmp(r.dev[1].serial, "00M0AA000000002") == 0);

    /* it waits, asking nothing, until the owner picks one */
    int calls = net.http_calls;
    for (int i = 0; i < 5; i++) {
        fake_now += 5'000;
        assert(net_succeeded(printer_link_run(&link_)));
    }
    assert(net.http_calls == calls && printer_link_state(&link_) == PRINTER_LINK_CHOOSE);
    printer_link_choose(&link_, 7);   /* not on the list: ignored */
    assert(net_succeeded(printer_link_run(&link_)));
    assert(printer_link_state(&link_) == PRINTER_LINK_CHOOSE);

    printer_link_choose(&link_, 1);
    assert(net_succeeded(printer_link_run(&link_)));
    assert(net.http_calls == calls && net.opens == 1 && printer_link_state(&link_) == PRINTER_LINK_CONNECTING);
    printer_creds_t c;
    printer_creds_load(&kv.kv, &c);
    assert(strcmp(c.serial, "00M0AA000000002") == 0 && strcmp(c.name, "Caf?? X1") == 0);
    assert(read_link(&r) && r.state == PRINTER_LINK_CONNECTING && r.count == 2);
}

static void test_no_printer_and_retry(void)
{
    reset_with(TOKEN, "");
    net.devices = 0;
    assert(net_succeeded(printer_link_run(&link_)));
    assert(printer_link_state(&link_) == PRINTER_LINK_NO_PRINTER && net.opens == 0);
    printer_link_rec_t r;
    assert(read_link(&r) && r.state == PRINTER_LINK_NO_PRINTER && r.count == 0);

    int binds = net.bind_calls;
    fake_now += 10'000;
    assert(net_succeeded(printer_link_run(&link_)));
    assert(net.bind_calls == binds);   /* not before the wait is over */

    /* Try again asks at once, and now there is a printer */
    net.devices = 1;
    printer_link_retry(&link_);
    assert(net_succeeded(printer_link_run(&link_)));
    assert(net.bind_calls == binds + 1 && printer_link_state(&link_) == PRINTER_LINK_CONNECTING);

    /* without a tap, the link looks again by itself after 30 s, then 60 s */
    reset_with(TOKEN, "");
    net.devices = 0;
    assert(net_succeeded(printer_link_run(&link_)));
    binds = net.bind_calls;
    fake_now += PRINTER_LINK_RETRY_MIN_MS + 1;
    assert(net_succeeded(printer_link_run(&link_)));
    assert(net.bind_calls == binds + 1 && printer_link_state(&link_) == PRINTER_LINK_NO_PRINTER);
    fake_now += PRINTER_LINK_RETRY_MIN_MS + 1;
    assert(net_succeeded(printer_link_run(&link_)));
    assert(net.bind_calls == binds + 1);   /* the second wait is twice as long */
    fake_now += PRINTER_LINK_RETRY_MIN_MS + 1;
    assert(net_succeeded(printer_link_run(&link_)));
    assert(net.bind_calls == binds + 2);
}

static void test_unreachable_and_retry(void)
{
    reset_with(TOKEN, "");
    net.http_fails = true;
    assert(net_succeeded(printer_link_run(&link_)));
    printer_link_rec_t r;
    assert(read_link(&r) && r.state == PRINTER_LINK_UNREACHABLE);
    int calls = net.http_calls;
    fake_now += 5'000;
    assert(net_succeeded(printer_link_run(&link_)) && net.http_calls == calls);   /* waiting */
    net.http_fails = false;
    net.devices = 1;
    printer_link_retry(&link_);
    assert(net_succeeded(printer_link_run(&link_)));
    assert(printer_link_state(&link_) == PRINTER_LINK_CONNECTING);

    /* a different token while waiting is tried at once */
    reset_with(TOKEN, "");
    net.http_fails = true;
    assert(net_succeeded(printer_link_run(&link_)));
    net.http_fails = false;
    net.devices = 1;
    {
        printer_creds_t c;
        assert(printer_creds_make(&c, TOKEN2, "", PRINTER_REGION_GLOBAL) == PRINTER_CREDS_OK);
        assert(printer_creds_save(&kv.kv, &c));
    }
    assert(net_succeeded(printer_link_run(&link_)));
    assert(printer_link_state(&link_) == PRINTER_LINK_CONNECTING);

    /* refused while looking for the printer */
    reset_with(TOKEN, "");
    net.http_status = 403;
    assert(net_succeeded(printer_link_run(&link_)));
    assert(read_link(&r) && r.state == PRINTER_LINK_REFUSED);
}

int main(void)
{
    test_user_from_profile();
    test_no_printer();
    test_connect_flow();
    test_reports();
    test_big_message_is_skipped();
    test_keeping_alive();
    test_drops();
    test_refused();
    test_forget_and_region();
    test_removed_while_connected();
    test_stale_token_is_not_saved_back();
    test_bind_parse();
    test_finds_the_printer();
    test_several_printers();
    test_no_printer_and_retry();
    test_unreachable_and_retry();
    printf("test_printer_link OK\n");
    return 0;
}
