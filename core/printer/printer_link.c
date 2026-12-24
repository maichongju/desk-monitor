#define LOG_TAG "printer"

#include "printer/printer_link.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "base/json.h"
#include "base/logger.h"
#include "printer/bambu_report.h"
#include "printer/mqtt.h"

constexpr size_t MAX_BODY = PRINTER_LINK_RX_MAX - 8;   /* the largest packet that still fits the buffer with its header */
constexpr uint32_t PING_MS = PRINTER_LINK_KEEPALIVE_S * 500;

static uint32_t hash_token(const char *s)
{
    uint32_t h = 2166136261u;   /* FNV-1a: only to tell tokens apart, not for secrecy */
    for (; *s; s++) {
        h = (h ^ (unsigned char)*s) * 16777619u;
    }
    return h;
}

static const char *api_base(printer_region_t r)
{
    return r == PRINTER_REGION_CN ? "https://api.bambulab.cn" : "https://api.bambulab.com";
}

static const char *broker(printer_region_t r)
{
    return r == PRINTER_REGION_CN ? "cn.mqtt.bambulab.com" : "us.mqtt.bambulab.com";
}

void printer_link_init(printer_link_t *l, const printer_link_cfg_t *cfg)
{
    memset(l, 0, sizeof *l);
    l->cfg = *cfg;
    l->state = PRINTER_LINK_OFF;
    l->retry_ms = PRINTER_LINK_RETRY_MIN_MS;
    l->creds_revision = printer_creds_revision();
    atomic_init(&l->cmd_choose, -1);
    atomic_init(&l->cmd_retry, false);
    printer_rec_init(&l->rec);
}

printer_link_state_t printer_link_state(const printer_link_t *l)
{
    return l->state;
}

void printer_link_choose(printer_link_t *l, int index)
{
    atomic_store(&l->cmd_choose, index);
}

void printer_link_retry(printer_link_t *l)
{
    atomic_store(&l->cmd_retry, true);
}

/* ---- reading what the account service says ---- */

bool printer_link_user_from_profile(const char *json, size_t len, char user[PRINTER_USER_MAX])
{
    json_t obj = json_parse(json, len);
    if (!json_present(obj) || obj.p[0] != '{') {
        return false;
    }
    char   id[PRINTER_USER_MAX - 2] = "";
    double d;
    json_t v = json_get(obj, "uid");
    if (!json_str(v, id, sizeof id) && json_num(v, &d) && d > 0 && d < 1e15) {
        snprintf(id, sizeof id, "%.0f", d);
    }
    if (id[0] == '\0') {
        return false;
    }
    for (const char *p = id; *p; p++) {
        if (!isdigit((unsigned char)*p)) {
            return false;   /* the broker's user names are "u_" and digits */
        }
    }
    snprintf(user, PRINTER_USER_MAX, "u_%s", id);
    return true;
}

/* Copies `in` into `out` as printable ASCII (anything else becomes '?'), cut to fit. */
static void ascii_copy(char *out, size_t cap, const char *in)
{
    size_t o = 0;
    for (; *in && o + 1 < cap; in++) {
        unsigned char c = (unsigned char)*in;
        out[o++] = c >= 32 && c < 127 ? (char)c : '?';
    }
    out[o] = '\0';
}

size_t printer_link_devices_from_bind(const char *json, size_t len, printer_device_t *out, size_t max)
{
    json_t devs = json_get(json_parse(json, len), "devices");
    size_t n = json_len(devs), count = 0;
    for (size_t i = 0; i < n && count < max; i++) {
        json_t d = json_at(devs, i);
        printer_device_t pd = {};
        char id[32] = "";
        if (!json_str(json_get(d, "dev_id"), id, sizeof id) || strlen(id) != PRINTER_SERIAL_LEN) {
            continue;
        }
        bool ok = true;
        for (size_t k = 0; k < PRINTER_SERIAL_LEN; k++) {
            ok = ok && isalnum((unsigned char)id[k]);
            pd.serial[k] = (char)toupper((unsigned char)id[k]);
        }
        if (!ok) {
            continue;
        }
        char text[64] = "";
        (void)json_str(json_get(d, "dev_product_name"), text, sizeof text);
        ascii_copy(pd.model, sizeof pd.model, text);
        text[0] = '\0';
        (void)json_str(json_get(d, "name"), text, sizeof text);
        ascii_copy(pd.name, sizeof pd.name, text[0] != '\0' ? text : pd.model);
        json_t on = json_get(d, "online");
        pd.online = on.p != nullptr && on.p[0] == 't';   /* the JSON word true */
        out[count++] = pd;
    }
    return count;
}

/* ---- state ---- */

/* Sets the state and tells the screens. */
static void set_state(printer_link_t *l, printer_link_state_t st, uint32_t now)
{
    l->state = st;
    l->said = true;
    l->pub.state = st;
    (void)store_publish(l->cfg.store, STORE_PRINTER_LINK, &l->pub, sizeof l->pub, SRC_LIVE, now);
}

static void go_down(printer_link_t *l, uint32_t now)
{
    l->cfg.tls->close(l->cfg.tls->ctx);
    l->rx_len = 0;
    l->skip = 0;
    l->subscribed = false;
    set_state(l, PRINTER_LINK_DOWN, now);
}

/* The owner removed or replaced the sign-in: what was built on the old one goes. The run then starts over. A refusal
 * stays, so that saving the same token again does not try it again. */
static void forget_session(printer_link_t *l, uint32_t now)
{
    l->creds_revision = printer_creds_revision();
    l->pub.count = 0;
    l->retry_ms = PRINTER_LINK_RETRY_MIN_MS;
    printer_rec_init(&l->rec);   /* the next printer's reports are not merged into this one's */
    if (l->state == PRINTER_LINK_CONNECTING || l->state == PRINTER_LINK_ONLINE) {
        LOG_I("printer link: the sign-in changed, disconnecting");
        go_down(l, now);
    } else if (l->state != PRINTER_LINK_OFF && l->state != PRINTER_LINK_REFUSED) {
        set_state(l, PRINTER_LINK_DOWN, now);
    }
}

static void refuse(printer_link_t *l, const char *why, uint32_t now)
{
    l->cfg.tls->close(l->cfg.tls->ctx);
    LOG_W("printer link: %s; sign in again", why);
    set_state(l, PRINTER_LINK_REFUSED, now);
}

/* Bambu or the network cannot be reached, or the account has no printer: the link looks again by itself after a while that
 * doubles up to a limit, or at once when the owner taps Try again. Nothing for the scheduler to back off. */
static bool wait_then_retry(printer_link_t *l, printer_link_state_t st, uint32_t now)
{
    l->retry_at = now + l->retry_ms;
    l->retry_ms = l->retry_ms * 2 > PRINTER_LINK_RETRY_MAX_MS ? PRINTER_LINK_RETRY_MAX_MS : l->retry_ms * 2;
    set_state(l, st, now);
    return true;
}

/* ---- sending ---- */

static bool send_all(printer_link_t *l, const uint8_t *buf, size_t n, uint32_t now)
{
    if (n == 0 || !l->cfg.tls->send(l->cfg.tls->ctx, buf, n)) {
        return false;
    }
    l->t_tx = now;
    return true;
}

static bool send_pushall(printer_link_t *l, uint32_t now)
{
    char    msg[160];
    uint8_t pkt[256];
    size_t  m = bambu_report_pushall(msg, sizeof msg, ++l->seq);
    size_t  n = m > 0 ? mqtt_publish(pkt, sizeof pkt, l->request_topic, msg, m) : 0;
    l->t_push = now;
    return send_all(l, pkt, n, now);
}

/* ---- asking the account service ---- */

static bool profile_sink(void *user, const void *data, size_t len)
{
    printer_link_t *l = user;
    if (l->profile_len + len > sizeof l->profile) {
        l->profile_over = true;
        return false;
    }
    memcpy(l->profile + l->profile_len, data, len);
    l->profile_len += len;
    return true;
}

typedef enum : uint8_t { ASK_OK, ASK_REFUSED, ASK_FAILED, ASK_OUTDATED } ask_t;

/* True when the owner saved or removed since `c` was loaded: it must not be kept or used any more. */
static bool outdated(const printer_creds_t *c)
{
    return c->revision != printer_creds_revision();
}

/* GET `path` of the account service with the token; the reply is left in l->profile. */
static ask_t ask(printer_link_t *l, const printer_creds_t *c, const char *path, uint32_t now)
{
    char auth[PRINTER_TOKEN_MAX + 32], url[128];
    snprintf(auth, sizeof auth, "Authorization: Bearer %s", c->token);
    snprintf(url, sizeof url, "%s%s", api_base(c->region), path);
    const char *const headers[] = {"User-Agent: SmartDashboard/0.1", "Accept: application/json", auth, nullptr};
    l->profile_len = 0;
    l->profile_over = false;
    hal_http_result_t r = l->cfg.http->get(l->cfg.http->ctx,
                                           &(hal_http_req_t){.url = url, .headers = headers, .timeout_ms = 10'000},
                                           profile_sink, l);
    memset(auth, 0, sizeof auth);
    if (outdated(c)) {
        return ASK_OUTDATED;   /* whatever the answer, it is about a sign-in that is gone */
    }
    if (r.err == HAL_HTTP_ERR_STATUS && (r.status == 401 || r.status == 403)) {
        refuse(l, "the account service did not accept the token", now);
        return ASK_REFUSED;
    }
    if (r.err != HAL_HTTP_OK || l->profile_over) {
        LOG_W("printer link: the account service did not answer (%s)", r.err == HAL_HTTP_OK ? "reply too big" : "request failed");
        return ASK_FAILED;
    }
    return ASK_OK;
}

/* Fills in the account number. */
static ask_t fetch_user(printer_link_t *l, printer_creds_t *c, uint32_t now)
{
    ask_t a = ask(l, c, "/v1/design-user-service/my/preference", now);
    if (a != ASK_OK) {
        return a;
    }
    if (!printer_link_user_from_profile(l->profile, l->profile_len, c->user)) {
        LOG_W("printer link: the account service named no account");
        return ASK_FAILED;
    }
    (void)printer_creds_update(l->cfg.kv, c);   /* kept, so the next start does not ask again */
    return ASK_OK;
}

static void pick(printer_link_t *l, printer_creds_t *c, const printer_device_t *d)
{
    memcpy(c->serial, d->serial, sizeof c->serial);
    ascii_copy(c->name, sizeof c->name, d->name);
    (void)printer_creds_update(l->cfg.kv, c);
    LOG_I("printer link: printer chosen");
}

/* ---- starting ---- */

/* Everything up to a TLS connection with CONNECT sent. Returns true unless a connection that was up has dropped. */
static bool start(printer_link_t *l, uint32_t now)
{
    printer_creds_t c;
    printer_creds_load(l->cfg.kv, &c);
    if (!c.set) {
        if (l->state != PRINTER_LINK_OFF || !l->said) {   /* also at the start, or the page waits for a printer */
            LOG_I("printer link: no printer set up");
            l->pub.count = 0;
            set_state(l, PRINTER_LINK_OFF, now);
        }
        return true;
    }
    uint32_t hash = hash_token(c.token);
    bool     new_token = hash != l->token_hash;
    int      choose = atomic_exchange(&l->cmd_choose, -1);
    bool     retry = atomic_exchange(&l->cmd_retry, false);

    switch (l->state) {
    case PRINTER_LINK_REFUSED:
        if (!new_token) {
            memset(&c, 0, sizeof c);
            return true;   /* the same token that was refused: wait for a new one */
        }
        break;
    case PRINTER_LINK_NO_PRINTER:
    case PRINTER_LINK_UNREACHABLE:
        if (!new_token && !retry && (int32_t)(now - l->retry_at) < 0) {
            memset(&c, 0, sizeof c);
            return true;
        }
        break;
    case PRINTER_LINK_CHOOSE:
        if (!new_token && (choose < 0 || choose >= l->pub.count)) {
            memset(&c, 0, sizeof c);
            return true;   /* waiting for the owner to pick one */
        }
        break;
    default:
        break;
    }
    if (new_token) {
        l->token_hash = hash;
        l->pub.count = 0;
        l->retry_ms = PRINTER_LINK_RETRY_MIN_MS;
    }

    int64_t wall = l->cfg.clock->unix_s != nullptr ? l->cfg.clock->unix_s(l->cfg.clock->ctx) : 0;
    if (printer_creds_expired(&c, wall > 0 ? (uint32_t)wall : 0)) {
        refuse(l, "the sign-in has expired", now);
        memset(&c, 0, sizeof c);
        return true;
    }

    bool chosen = l->state == PRINTER_LINK_CHOOSE && choose >= 0 && choose < l->pub.count;   /* from the list on the screen */
    ask_t a = ASK_OK;
    if ((c.user[0] == '\0' || c.serial[0] == '\0') && !chosen) {
        set_state(l, PRINTER_LINK_FINDING, now);
    }
    if (c.user[0] == '\0') {
        a = fetch_user(l, &c, now);
    }
    if (a == ASK_OK && c.serial[0] == '\0') {
        if (chosen) {
            pick(l, &c, &l->pub.dev[choose]);
        } else {
            a = ask(l, &c, "/v1/iot-service/api/user/bind", now);
            if (a == ASK_OK) {
                l->pub.count = (uint8_t)printer_link_devices_from_bind(l->profile, l->profile_len, l->pub.dev,
                                                                       PRINTER_LINK_DEVICES_MAX);
                if (l->pub.count == 0) {
                    LOG_W("printer link: the account has no printer");
                    memset(&c, 0, sizeof c);
                    return wait_then_retry(l, PRINTER_LINK_NO_PRINTER, now);
                }
                if (l->pub.count == 1) {
                    pick(l, &c, &l->pub.dev[0]);
                } else {
                    LOG_I("printer link: %u printers on the account, waiting for a choice", (unsigned)l->pub.count);
                    memset(&c, 0, sizeof c);
                    set_state(l, PRINTER_LINK_CHOOSE, now);
                    return true;
                }
            }
        }
    }
    if (a == ASK_REFUSED || a == ASK_OUTDATED) {
        memset(&c, 0, sizeof c);
        return true;   /* refused is final until a different token is saved; an outdated run is redone by the next */
    }
    if (a == ASK_FAILED) {
        memset(&c, 0, sizeof c);
        return wait_then_retry(l, PRINTER_LINK_UNREACHABLE, now);
    }

    snprintf(l->report_topic, sizeof l->report_topic, "device/%s/report", c.serial);
    snprintf(l->request_topic, sizeof l->request_topic, "device/%s/request", c.serial);
    if (!l->cfg.tls->open(l->cfg.tls->ctx, broker(c.region), 8883, PRINTER_LINK_OPEN_MS)) {
        LOG_W("printer link: cannot reach the broker");
        memset(&c, 0, sizeof c);
        return wait_then_retry(l, PRINTER_LINK_UNREACHABLE, now);
    }
    if (outdated(&c)) {   /* removed or replaced while we were connecting: do not sign in with it */
        l->cfg.tls->close(l->cfg.tls->ctx);
        memset(&c, 0, sizeof c);
        return true;
    }
    char    client[24];
    uint8_t pkt[PRINTER_TOKEN_MAX + 160];
    snprintf(client, sizeof client, "dash-%08x", (unsigned)(now ^ hash));
    size_t n = mqtt_connect(pkt, sizeof pkt, client, c.user, c.token, PRINTER_LINK_KEEPALIVE_S);
    bool sent = send_all(l, pkt, n, now);
    memset(pkt, 0, sizeof pkt);
    memset(&c, 0, sizeof c);
    if (!sent) {
        go_down(l, now);
        return false;
    }
    l->t_state = l->t_rx = now;
    l->rx_len = 0;
    l->skip = 0;
    l->subscribed = false;
    l->retry_ms = PRINTER_LINK_RETRY_MIN_MS;
    set_state(l, PRINTER_LINK_CONNECTING, now);
    LOG_I("printer link: connecting");
    return true;
}

/* ---- the stream ---- */

/* The printer's own warning is shown as "1 warning" by the page; the log says which one, once per change, so the code
 * can be looked up on Bambu's wiki. `payload` is the report just applied. */
static void log_health(printer_link_t *l, const char *payload, size_t len)
{
    if (l->rec.error == l->logged_error && l->rec.hms_count == l->logged_hms) {
        return;
    }
    l->logged_error = l->rec.error;
    l->logged_hms = l->rec.hms_count;
    char hms[200] = "";
    for (size_t i = 0; i + 7 < len; i++) {
        if (memcmp(payload + i, "\"hms\":[", 7) == 0) {
            size_t n = 0;
            for (size_t j = i + 6; j < len && n + 1 < sizeof hms; j++) {
                hms[n++] = payload[j];
                if (payload[j] == ']') {
                    break;
                }
            }
            hms[n] = '\0';
            break;
        }
    }
    LOG_I("printer link: health: print_error %u (0x%08X), %u health message(s) %s", (unsigned)l->rec.error,
          (unsigned)l->rec.error, (unsigned)l->rec.hms_count, hms);
}

/* Returns false when the connection should be dropped (or was refused and is already closed). */
static bool handle(printer_link_t *l, const mqtt_pkt_t *p, uint32_t now)
{
    switch (p->type) {
    case MQTT_CONNACK: {
        if (p->rc == 4 || p->rc == 5) {
            refuse(l, "the broker did not accept the token", now);
            return false;
        }
        uint8_t pkt[128];
        return p->rc == 0 && send_all(l, pkt, mqtt_subscribe(pkt, sizeof pkt, 1, l->report_topic), now);
    }
    case MQTT_SUBACK:
        if (p->rc == 0x80) {
            LOG_W("printer link: the broker refused the subscription");
            return false;
        }
        l->subscribed = true;
        set_state(l, PRINTER_LINK_ONLINE, now);
        LOG_I("printer link: online");
        return send_pushall(l, now);
    case MQTT_PUBLISH:
        if (l->state == PRINTER_LINK_ONLINE && p->topic_len == strlen(l->report_topic) &&
            memcmp(p->topic, l->report_topic, p->topic_len) == 0 &&
            bambu_report_apply(&l->rec, (const char *)p->payload, p->payload_len) == BAMBU_REPORT_APPLIED) {
            log_health(l, (const char *)p->payload, p->payload_len);
            (void)store_publish(l->cfg.store, STORE_PRINTER, &l->rec, sizeof l->rec, SRC_LIVE, now);
        }
        return true;
    case MQTT_BAD:
        LOG_W("printer link: the broker sent something that is not MQTT");
        return false;
    default:
        return true;
    }
}

/* Reads what has arrived and handles each packet. False when the link has to be dropped. */
static bool pump(printer_link_t *l, uint32_t now)
{
    for (int reads = 0; reads < 8; reads++) {
        int n = l->cfg.tls->recv(l->cfg.tls->ctx, l->rx + l->rx_len, PRINTER_LINK_RX_MAX - l->rx_len, 0);
        if (n < 0) {
            LOG_W("printer link: the connection closed");
            return false;
        }
        if (n == 0) {
            return true;
        }
        l->rx_len += (size_t)n;
        l->t_rx = now;

        size_t off = 0;
        for (;;) {
            if (l->skip > 0) {
                size_t d = l->rx_len - off < l->skip ? l->rx_len - off : l->skip;
                off += d;
                l->skip -= d;
                if (l->skip > 0) {
                    break;
                }
            }
            mqtt_pkt_t p = mqtt_next(l->rx + off, l->rx_len - off, MAX_BODY);
            if (p.type == MQTT_NEED_MORE) {
                break;
            }
            off += p.used;
            if (p.type == MQTT_SKIP) {
                LOG_W("printer link: a message of %u bytes is too big and was dropped", (unsigned)p.skip);
                l->skip = p.skip;
                continue;
            }
            if (!handle(l, &p, now)) {
                return false;   /* `handle` already closed a refused connection; a plain drop is closed by the caller */
            }
            if (l->state == PRINTER_LINK_REFUSED) {
                return false;
            }
        }
        memmove(l->rx, l->rx + off, l->rx_len - off);
        l->rx_len -= off;
    }
    return true;
}

static bool run_once(printer_link_t *l)
{
    uint32_t now = l->cfg.clock->now_ms(l->cfg.clock->ctx);

    if (l->creds_revision != printer_creds_revision()) {
        forget_session(l, now);
    }
    if (l->state != PRINTER_LINK_CONNECTING && l->state != PRINTER_LINK_ONLINE) {
        return start(l, now);
    }

    if (!pump(l, now)) {
        if (l->state != PRINTER_LINK_REFUSED) {
            go_down(l, now);
            return false;
        }
        return true;   /* refused is final: nothing to back off */
    }
    if (l->state == PRINTER_LINK_CONNECTING) {
        if (now - l->t_state >= PRINTER_LINK_CONNECT_MS) {
            LOG_W("printer link: the broker did not answer");
            l->why = net_result(NET_TIMEOUT);
            go_down(l, now);
            return false;
        }
        return true;
    }
    /* online */
    if (now - l->t_rx >= PRINTER_LINK_SILENCE_MS) {
        LOG_W("printer link: silent for too long, reconnecting");
        l->why = net_result(NET_TIMEOUT);
        go_down(l, now);
        return false;
    }
    bool ok = true;
    if (now - l->t_push >= PRINTER_LINK_PUSHALL_MS) {
        ok = send_pushall(l, now);
    }
    if (ok && now - l->t_tx >= PING_MS) {
        uint8_t pkt[2];
        ok = send_all(l, pkt, mqtt_pingreq(pkt, sizeof pkt), now);
    }
    if (!ok) {
        LOG_W("printer link: send failed");
        go_down(l, now);
        return false;
    }
    return true;
}

net_result_t printer_link_run(void *link)
{
    printer_link_t *l = link;
    l->why = net_result(NET_OK);
    if (run_once(l)) {
        return net_result(NET_OK);
    }
    /* A connection that was up has dropped: a silent broker is a timeout, a failed send or a lost stream is the connection. */
    return l->why.status != NET_OK ? l->why : net_result(NET_NO_CONNECTION);
}
