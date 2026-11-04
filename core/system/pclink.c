#include "system/pclink.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "base/json.h"

/* ---- reading ---- */

static json_t root_of(const char *text, size_t len)
{
    json_t r = {};
    if (text == nullptr || len == 0 || len > PCLINK_MAX_MSG) {
        return r;
    }
    r = json_parse(text, len);
    if (!json_present(r) || *r.p != '{') {
        return (json_t){};
    }
    return r;
}

pclink_msg_t pclink_msg_type(const char *text, size_t len)
{
    static const struct {
        const char  *name;
        pclink_msg_t type;
    } TYPES[] = {{"hello", PCLINK_MSG_HELLO}, {"welcome", PCLINK_MSG_WELCOME}, {"error", PCLINK_MSG_ERROR},
                 {"sys", PCLINK_MSG_SYS},     {"ping", PCLINK_MSG_PING},       {"pong", PCLINK_MSG_PONG}};
    json_t r = root_of(text, len);
    char   t[16];
    if (!json_present(r) || !json_str(json_get(r, "t"), t, sizeof t)) {
        return PCLINK_MSG_UNKNOWN;
    }
    for (size_t i = 0; i < sizeof TYPES / sizeof TYPES[0]; i++) {
        if (strcmp(t, TYPES[i].name) == 0) {
            return TYPES[i].type;
        }
    }
    return PCLINK_MSG_UNKNOWN;
}

/* A number scaled by `scale`, or missing when absent, the wrong type or outside lo..hi (lo excluded when
 * `lo_open`). */
static opt_f32_t num(json_t obj, const char *key, double lo, double hi, bool lo_open, double scale)
{
    opt_f32_t r = {};
    double    v;
    if (json_num(json_get(obj, key), &v) && !isnan(v) && v <= hi && (lo_open ? v > lo : v >= lo)) {
        opt_f32_set(&r, (float)(v * scale));
    }
    return r;
}

static void text_of(json_t obj, const char *key, char *out, size_t cap)
{
    if (!json_str(json_get(obj, key), out, cap)) {
        out[0] = '\0';
    }
}

/* Both go when the used one is above the total. */
static void pair_check(opt_f32_t *used, opt_f32_t *total)
{
    if (used->valid && total->valid && used->v > total->v) {
        opt_f32_clear(used);
        opt_f32_clear(total);
    }
}

bool pclink_parse_sys(const char *msg, size_t len, telemetry_t *out, int64_t *seq)
{
    json_t r = root_of(msg, len);
    char   t[8];
    if (!json_present(r) || !json_str(json_get(r, "t"), t, sizeof t) || strcmp(t, "sys") != 0) {
        return false;
    }

    telemetry_t s = {};
    json_t      cpu = json_get(r, "cpu"), gpu = json_get(r, "gpu"), ram = json_get(r, "ram"),
           net = json_get(r, "net"), io = json_get(r, "disk_io");

    s.cpu_usage = num(cpu, "load", 0, 100, false, 1);
    s.cpu_temp = num(cpu, "temp", 0, 150, false, 1);
    s.cpu_clock = num(cpu, "clock_ghz", 0, 10, false, 1);
    s.cpu_power = num(cpu, "power_w", 0, 1500, false, 1);
    s.cpu_tdp = num(cpu, "tdp_w", 0, 1500, true, 1);

    s.gpu_usage = num(gpu, "load", 0, 100, false, 1);
    s.gpu_temp = num(gpu, "temp", 0, 150, false, 1);
    s.gpu_clock = num(gpu, "clock_ghz", 0, 10, false, 1);
    s.vram_used = num(gpu, "vram_used_gb", 0, 1024, false, 1);
    s.vram_total = num(gpu, "vram_total_gb", 0, 1024, true, 1);
    pair_check(&s.vram_used, &s.vram_total);
    text_of(gpu, "name", s.gpu_name, sizeof s.gpu_name);

    s.ram_used = num(ram, "used_gb", 0, 1e6, false, 1);
    s.ram_total = num(ram, "total_gb", 0, 1e6, true, 1);
    pair_check(&s.ram_used, &s.ram_total);

    s.net_rx = num(net, "down_bytes_s", 0, 1e10, false, 1e-6);
    s.net_tx = num(net, "up_bytes_s", 0, 1e10, false, 1e-6);
    s.ping_ms = num(net, "ping_ms", 0, 5000, false, 1);
    text_of(net, "name", s.net_name, sizeof s.net_name);

    s.disk_read = num(io, "read_bytes_s", 0, 1e10, false, 1e-6);
    s.disk_write = num(io, "write_bytes_s", 0, 1e10, false, 1e-6);

    json_t disks = json_get(r, "disks");
    size_t n = json_len(disks);
    for (size_t i = 0; i < n && s.disk_count < TELEMETRY_DISKS_MAX; i++) {
        json_t           d = json_at(disks, i);
        telemetry_disk_t e = {};
        opt_f32_t        used = num(d, "used_pct", 0, 100, false, 1), total = num(d, "total_gb", 0, 1e9, true, 1);
        text_of(d, "id", e.id, sizeof e.id);
        if (e.id[0] == '\0' || !used.valid || !total.valid) {
            continue;
        }
        e.used_pct = used.v;
        e.total_gb = total.v;
        s.disks[s.disk_count++] = e;
    }

    if (seq != nullptr) {
        double v;
        *seq = (json_num(json_get(r, "seq"), &v) && v >= 0 && v < 9e15) ? (int64_t)v : -1;
    }
    s.hist = out->hist;
    s.received = out->received;
    s.last_update_ms = out->last_update_ms;
    *out = s;
    return true;
}

bool pclink_parse_hello(const char *msg, size_t len, pclink_hello_t *out)
{
    json_t         r = root_of(msg, len);
    double         proto;
    pclink_hello_t h = {};
    if (!json_present(r) || pclink_msg_type(msg, len) != PCLINK_MSG_HELLO ||
        !json_num(json_get(r, "proto"), &proto) || !json_str(json_get(r, "token"), h.token, sizeof h.token)) {
        return false;
    }
    h.proto = (int)proto;
    text_of(r, "agent", h.agent, sizeof h.agent);
    text_of(r, "pc", h.pc, sizeof h.pc);
    *out = h;
    return true;
}

bool pclink_parse_welcome(const char *msg, size_t len, pclink_welcome_t *out)
{
    json_t           r = root_of(msg, len);
    double           proto, interval;
    pclink_welcome_t w = {};
    if (!json_present(r) || pclink_msg_type(msg, len) != PCLINK_MSG_WELCOME ||
        !json_num(json_get(r, "proto"), &proto) || !json_num(json_get(r, "interval_ms"), &interval) ||
        interval < 0 || interval > 3'600'000) {
        return false;
    }
    w.proto = (int)proto;
    w.interval_ms = (uint32_t)interval;
    text_of(r, "device", w.device, sizeof w.device);
    *out = w;
    return true;
}

/* ---- building ---- */

/* Copies `s` as the inside of a JSON string. */
static void escaped(char *dst, size_t cap, const char *s)
{
    size_t o = 0;
    for (; *s != '\0' && o + 2 < cap; s++) {
        if ((unsigned char)*s < 0x20) {
            continue;
        }
        if (*s == '"' || *s == '\\') {
            dst[o++] = '\\';
        }
        dst[o++] = *s;
    }
    dst[o] = '\0';
}

static size_t finish(int n, size_t cap)
{
    return (n > 0 && (size_t)n < cap) ? (size_t)n : 0;
}

size_t pclink_build_hello(char *buf, size_t cap, const pclink_hello_t *h)
{
    char agent[48], pc[64], token[132];
    escaped(agent, sizeof agent, h->agent);
    escaped(pc, sizeof pc, h->pc);
    escaped(token, sizeof token, h->token);
    return finish(snprintf(buf, cap, "{\"t\":\"hello\",\"proto\":%d,\"agent\":\"%s\",\"pc\":\"%s\",\"token\":\"%s\"}",
                           h->proto, agent, pc, token), cap);
}

size_t pclink_build_welcome(char *buf, size_t cap, const pclink_welcome_t *w)
{
    char device[48];
    escaped(device, sizeof device, w->device);
    return finish(snprintf(buf, cap, "{\"t\":\"welcome\",\"proto\":%d,\"device\":\"%s\",\"interval_ms\":%u}",
                           w->proto, device, (unsigned)w->interval_ms), cap);
}

size_t pclink_build_error(char *buf, size_t cap, const char *code, const char *msg)
{
    char c[24], m[96];
    escaped(c, sizeof c, code);
    escaped(m, sizeof m, msg);
    return finish(snprintf(buf, cap, "{\"t\":\"error\",\"code\":\"%s\",\"msg\":\"%s\"}", c, m), cap);
}

size_t pclink_build_ping(char *buf, size_t cap)
{
    return finish(snprintf(buf, cap, "{\"t\":\"ping\"}"), cap);
}

size_t pclink_build_pong(char *buf, size_t cap)
{
    return finish(snprintf(buf, cap, "{\"t\":\"pong\"}"), cap);
}

/* ---- session ---- */

void pclink_init(pclink_t *l, const pclink_cfg_t *cfg)
{
    *l = (pclink_t){.cfg = *cfg, .interval_ms = PCLINK_DEFAULT_INTERVAL_MS, .last_seq = -1};
}

void pclink_set_interval(pclink_t *l, uint32_t interval_ms)
{
    l->interval_ms = interval_ms;
    l->welcome_due = true;
}

static void send_msg(pclink_t *l, size_t n, const char *buf, uint32_t now)
{
    if (n > 0 && l->cfg.io->send(l->cfg.io->ctx, buf, n)) {
        l->last_tx_ms = now;
    }
}

static void refuse(pclink_t *l, const char *code, const char *msg, uint32_t now)
{
    char buf[160];
    send_msg(l, pclink_build_error(buf, sizeof buf, code, msg), buf, now);
    l->cfg.io->close(l->cfg.io->ctx);
    l->linked = false;
}

static void send_welcome(pclink_t *l, uint32_t now)
{
    char             buf[128];
    pclink_welcome_t w = {.proto = PCLINK_PROTO, .interval_ms = l->interval_ms};
    snprintf(w.device, sizeof w.device, "%s", l->cfg.device_version ? l->cfg.device_version : "");
    send_msg(l, pclink_build_welcome(buf, sizeof buf, &w), buf, now);
    l->welcome_due = false;
}

static void on_hello(pclink_t *l, const char *msg, size_t n, uint32_t now)
{
    pclink_hello_t h;
    if (!pclink_parse_hello(msg, n, &h)) {
        l->bad_messages++;
        refuse(l, "proto", "bad hello", now);
        return;
    }
    if (h.proto != PCLINK_PROTO && h.proto != PCLINK_PROTO - 1) {   /* its own version and one older */
        refuse(l, "proto", "unsupported version", now);
        return;
    }
    if (l->cfg.verify != nullptr && !l->cfg.verify(l->cfg.verify_user, h.token)) {
        refuse(l, "auth", "wrong token", now);
        return;
    }
    snprintf(l->pc_name, sizeof l->pc_name, "%s", h.pc);
    l->linked = true;
    l->last_seq = -1;
    send_welcome(l, now);
}

static void on_sys(pclink_t *l, const char *msg, size_t n, uint32_t now)
{
    int64_t seq;
    if (!l->linked || !pclink_parse_sys(msg, n, &l->cur, &seq)) {
        l->bad_messages++;
        return;
    }
    if (seq >= 0) {
        if (l->last_seq >= 0 && seq > l->last_seq + 1) {
            l->lost_samples += (uint32_t)(seq - l->last_seq - 1);
        }
        l->last_seq = seq;
    }
    l->samples++;
    telemetry_mark_updated(&l->cur, now);
    sys_history_push(&l->cur.hist, &l->cur);
    (void)store_publish(l->cfg.store, STORE_SYS, &l->cur, sizeof l->cur, SRC_LIVE, now);
}

bool pclink_run(void *self)
{
    pclink_t           *l = self;
    const hal_pclink_t *io = l->cfg.io;
    uint32_t            now = l->cfg.clock->now_ms(l->cfg.clock->ctx);

    if (!io->connected(io->ctx)) {
        l->linked = false;
        l->was_connected = false;
        return true;
    }
    if (!l->was_connected) {
        l->was_connected = true;
        l->linked = false;
        l->last_rx_ms = l->last_tx_ms = now;
    }

    char *buf = l->rx;
    for (int k = 0; k < 16; k++) {
        size_t n = io->recv(io->ctx, buf, PCLINK_MAX_MSG + 1);
        if (n == 0) {
            break;
        }
        l->last_rx_ms = now;
        if (n > PCLINK_MAX_MSG) {   /* too long: the platform cut it */
            l->bad_messages++;
            refuse(l, "proto", "message too long", now);
            return true;
        }
        buf[n] = '\0';
        switch (pclink_msg_type(buf, n)) {
        case PCLINK_MSG_HELLO:
            on_hello(l, buf, n, now);
            break;
        case PCLINK_MSG_SYS:
            on_sys(l, buf, n, now);
            break;
        case PCLINK_MSG_PING: {
            char pong[24];
            send_msg(l, pclink_build_pong(pong, sizeof pong), pong, now);
            break;
        }
        case PCLINK_MSG_PONG:
            break;
        default:
            l->bad_messages++;
            break;
        }
        if (!io->connected(io->ctx)) {   /* refused and closed above */
            return true;
        }
    }

    if (l->linked && l->welcome_due) {
        send_welcome(l, now);
    }
    uint32_t quiet = now - l->last_rx_ms;
    if (quiet > PCLINK_DEAD_AFTER_MS) {
        io->close(io->ctx);
        l->linked = false;
    } else if (quiet > PCLINK_PING_AFTER_MS && now - l->last_tx_ms > PCLINK_PING_AFTER_MS) {
        char ping[24];
        send_msg(l, pclink_build_ping(ping, sizeof ping), ping, now);
    }
    return true;
}
