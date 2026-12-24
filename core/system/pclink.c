#define LOG_TAG "pclink"

#include "system/pclink.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "base/json.h"
#include "base/logger.h"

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
                 {"sys", PCLINK_MSG_SYS},     {"ping", PCLINK_MSG_PING},       {"pong", PCLINK_MSG_PONG},
                 {"pair", PCLINK_MSG_PAIR},   {"paired", PCLINK_MSG_PAIRED},
                 {"get", PCLINK_MSG_GET},     {"settings", PCLINK_MSG_SETTINGS},
                 {"patch", PCLINK_MSG_PATCH}, {"patched", PCLINK_MSG_PATCHED}, {"usage", PCLINK_MSG_USAGE},
                 {"refresh", PCLINK_MSG_REFRESH}};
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
           net = json_get(r, "net");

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

/* A time between 2020 and 2100 in Unix seconds, else 0. */
static int64_t unix_time(json_t obj, const char *key)
{
    double v;
    return json_num(json_get(obj, key), &v) && v >= 1'577'836'800.0 && v <= 4'102'444'800.0 ? (int64_t)v : 0;
}

static usage_window_t window_of(json_t obj)
{
    usage_window_t w = {};
    opt_f32_t      pct = num(obj, "used_pct", 0, 100, false, 1);
    if (pct.valid) {
        w = (usage_window_t){.have = true, .pct = (uint8_t)lroundf(pct.v), .resets_at = unix_time(obj, "resets_at")};
    }
    return w;
}

bool pclink_parse_usage(const char *msg, size_t len, usage_rec_t *out)
{
    json_t r = root_of(msg, len);
    if (!json_present(r) || pclink_msg_type(msg, len) != PCLINK_MSG_USAGE) {
        return false;
    }
    usage_rec_t u = {.sent_at = unix_time(r, "now")};
    if (u.sent_at == 0) {
        return false;
    }
    static const char *const KEYS[USAGE_SERVICES] = {[USAGE_CLAUDE] = "claude", [USAGE_CODEX] = "codex"};
    static const char *const STATUS[] = {[USAGE_STATUS_UNKNOWN] = "", [USAGE_STATUS_OK] = "ok",
                                         [USAGE_STATUS_PROBLEM] = "problem", [USAGE_STATUS_DOWN] = "down"};
    u.linked = true;
    json_t status = json_get(r, "status"), answers = json_get(r, "answers");
    char   word[16];
    for (int i = 0; i < USAGE_SERVICES; i++) {
        if (json_str(json_get(status, KEYS[i]), word, sizeof word)) {
            for (size_t s = USAGE_STATUS_OK; s <= USAGE_STATUS_DOWN; s++) {
                if (strcmp(word, STATUS[s]) == 0) {
                    u.status[i] = (usage_status_t)s;
                }
            }
        }
        for (size_t a = 0; a < json_len(answers) && a < 8; a++) {
            if (json_str(json_at(answers, a), word, sizeof word) && strcmp(word, KEYS[i]) == 0) {
                u.answers[i] = 1;
            }
        }
    }
    for (int i = 0; i < USAGE_SERVICES; i++) {
        json_t          from = json_get(r, KEYS[i]);
        usage_service_t s = {.read_at = unix_time(from, "read_at"),
                             .session = window_of(json_get(from, "session")),
                             .week = window_of(json_get(from, "week"))};
        if (s.read_at != 0 && (s.session.have || s.week.have)) {
            s.have = true;
            u.service[i] = s;
        }
    }
    *out = u;
    return true;
}

bool pclink_parse_hello(const char *msg, size_t len, pclink_hello_t *out)
{
    json_t         r = root_of(msg, len);
    double         proto;
    pclink_hello_t h = {};
    if (!json_present(r) || pclink_msg_type(msg, len) != PCLINK_MSG_HELLO ||
        !json_num(json_get(r, "proto"), &proto)) {
        return false;
    }
    h.proto = (int)proto;
    (void)json_str(json_get(r, "token"), h.token, sizeof h.token);   /* optional: v1 has no login, so it is not checked */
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
    char access[12];
    text_of(r, "access", access, sizeof access);
    w.full = strcmp(access, "full") == 0;   /* absent or anything else: telemetry only */
    *out = w;
    return true;
}

bool pclink_parse_pair(const char *msg, size_t len, pclink_pair_t *out)
{
    json_t        r = root_of(msg, len);
    pclink_pair_t p = {};
    if (!json_present(r) || pclink_msg_type(msg, len) != PCLINK_MSG_PAIR || !json_str(json_get(r, "code"), p.code, sizeof p.code)) {
        return false;
    }
    text_of(r, "pc", p.pc, sizeof p.pc);
    *out = p;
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
    return finish(snprintf(buf, cap, "{\"t\":\"welcome\",\"proto\":%d,\"device\":\"%s\",\"interval_ms\":%u,\"access\":\"%s\"}",
                           w->proto, device, (unsigned)w->interval_ms, w->full ? "full" : "telemetry"), cap);
}

size_t pclink_build_pair(char *buf, size_t cap, const pclink_pair_t *p)
{
    char code[32], pc[64];
    escaped(code, sizeof code, p->code);
    escaped(pc, sizeof pc, p->pc);
    return finish(snprintf(buf, cap, "{\"t\":\"pair\",\"code\":\"%s\",\"pc\":\"%s\"}", code, pc), cap);
}

size_t pclink_build_paired(char *buf, size_t cap, const char *token, const char *device)
{
    char t[PAIRING_TOKEN_LEN * 2 + 2], d[48];
    escaped(t, sizeof t, token);
    escaped(d, sizeof d, device);
    return finish(snprintf(buf, cap, "{\"t\":\"paired\",\"token\":\"%s\",\"device\":\"%s\"}", t, d), cap);
}

size_t pclink_build_patched(char *buf, size_t cap, int64_t id, bool ok, const char *error, const char *keys)
{
    char idpart[32] = "";
    if (id >= 0) {
        snprintf(idpart, sizeof idpart, "\"id\":%lld,", (long long)id);
    }
    if (ok) {
        return finish(snprintf(buf, cap, "{\"t\":\"patched\",%s\"ok\":true}", idpart), cap);
    }
    char e[32];
    escaped(e, sizeof e, error);
    if (keys != nullptr && keys[0] != '\0') {   /* `keys` is already JSON: the settings module quoted and escaped each name */
        return finish(snprintf(buf, cap, "{\"t\":\"patched\",%s\"ok\":false,\"error\":\"%s\",\"keys\":[%s]}", idpart, e, keys), cap);
    }
    return finish(snprintf(buf, cap, "{\"t\":\"patched\",%s\"ok\":false,\"error\":\"%s\"}", idpart, e), cap);
}

size_t pclink_build_error(char *buf, size_t cap, const char *code, const char *msg)
{
    char c[24], m[96];
    escaped(c, sizeof c, code);
    escaped(m, sizeof m, msg);
    return finish(snprintf(buf, cap, "{\"t\":\"error\",\"code\":\"%s\",\"msg\":\"%s\"}", c, m), cap);
}

size_t pclink_build_refresh(char *buf, size_t cap, unsigned services)
{
    services &= (1u << USAGE_SERVICES) - 1;
    const char *which = services == 1u << USAGE_CLAUDE ? ",\"service\":\"claude\""
                        : services == 1u << USAGE_CODEX ? ",\"service\":\"codex\""
                                                       : "";
    return services == 0 ? 0 : finish(snprintf(buf, cap, "{\"t\":\"refresh\"%s}", which), cap);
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

static void on_settings_changed(const char *key, void *user)
{
    (void)key;
    ((pclink_t *)user)->settings_due = true;   /* sent at the next run, so a burst of changes is one message */
}

void pclink_init(pclink_t *l, const pclink_cfg_t *cfg)
{
    *l = (pclink_t){.cfg = *cfg, .interval_ms = PCLINK_DEFAULT_INTERVAL_MS, .last_seq = -1};
    if (cfg->settings != nullptr && !settings_subscribe(cfg->settings, on_settings_changed, l)) {
        LOG_W("no free settings listener: the agent will not hear changes made on the device");
    }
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
    l->full = false;
}

static void send_welcome(pclink_t *l, uint32_t now)
{
    char             buf[160];
    pclink_welcome_t w = {.proto = PCLINK_PROTO, .interval_ms = l->interval_ms, .full = l->full};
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
    /* No token: telemetry only. A token that checks out: full access. A token that does not (a PC that was forgotten
     * on the device, or a stale config): refused, so the agent can tell the user to pair again. */
    bool full = false;
    if (h.token[0] != '\0' && l->cfg.verify != nullptr) {
        if (!l->cfg.verify(l->cfg.verify_user, h.token)) {
            refuse(l, "auth", "wrong token", now);
            return;
        }
        full = true;
    }
    snprintf(l->pc_name, sizeof l->pc_name, "%s", h.pc);
    l->linked = true;
    l->full = full;
    l->last_seq = -1;
    l->settings_due = full && l->cfg.settings != nullptr;   /* a paired agent gets the settings right after welcome */
    send_welcome(l, now);
}

static void send_settings(pclink_t *l, uint32_t now)
{
    l->settings_due = false;
    size_t n = settings_api_state(l->cfg.settings, "settings", l->tx, sizeof l->tx);
    send_msg(l, n, l->tx, now);
}

static void reply_patched(pclink_t *l, int64_t id, bool ok, const char *error, const char *keys, uint32_t now)
{
    char buf[320];
    send_msg(l, pclink_build_patched(buf, sizeof buf, id, ok, error, keys), buf, now);
}

/* `get`: the settings again, on request. Only a paired agent gets them; for anyone else it is just a stray message. */
static void on_get(pclink_t *l, uint32_t now)
{
    if (!l->linked || !l->full || l->cfg.settings == nullptr) {
        l->bad_messages++;
        return;
    }
    send_settings(l, now);
}

/* `patch`: change settings. A telemetry-only agent is told why and stays linked, since nothing it did was wrong for
 * telemetry. The answer carries the agent's `id`; the new state follows as a `settings` message. */
static void on_patch(pclink_t *l, const char *msg, size_t n, uint32_t now)
{
    if (!l->linked) {
        l->bad_messages++;
        return;
    }
    json_t  r = root_of(msg, n);
    double  idv;
    int64_t id = json_num(json_get(r, "id"), &idv) && idv >= 0 && idv < 9e15 ? (int64_t)idv : -1;
    if (!l->full) {
        reply_patched(l, id, false, "not_paired", nullptr, now);
        return;
    }
    if (l->cfg.settings == nullptr) {
        reply_patched(l, id, false, "unsupported", nullptr, now);
        return;
    }
    json_t body = json_get(r, "settings");
    char   bad[160];
    switch (settings_api_patch(l->cfg.settings, body.p, body.n, now, bad, sizeof bad)) {
    case SETTINGS_PATCH_OK:
        reply_patched(l, id, true, nullptr, nullptr, now);
        l->settings_due = true;   /* even when nothing changed: the agent gets the state it asked about */
        break;
    case SETTINGS_PATCH_BAD_JSON:
        reply_patched(l, id, false, "bad_json", nullptr, now);
        break;
    case SETTINGS_PATCH_EMPTY:
        reply_patched(l, id, false, "empty", nullptr, now);
        break;
    case SETTINGS_PATCH_BAD_VALUE:
        reply_patched(l, id, false, "bad_value", bad, now);
        break;
    }
}

/* A pairing attempt is a connection of its own: `pair` instead of hello, one answer, then the device closes. */
static void on_pair(pclink_t *l, const char *msg, size_t n, uint32_t now)
{
    pclink_pair_t p;
    char          buf[160], token[PAIRING_TOKEN_LEN + 1] = "";
    if (l->linked || l->cfg.pair == nullptr || !pclink_parse_pair(msg, n, &p)) {
        l->bad_messages++;
        refuse(l, "proto", "bad pair", now);
        return;
    }
    switch (l->cfg.pair(l->cfg.pair_user, p.code, p.pc, token, sizeof token)) {
    case PAIRING_OK:
        send_msg(l, pclink_build_paired(buf, sizeof buf, token, l->cfg.device_version ? l->cfg.device_version : ""), buf, now);
        l->cfg.io->close(l->cfg.io->ctx);
        break;
    case PAIRING_WRONG:
        refuse(l, "pair", "wrong code", now);
        break;
    case PAIRING_CLOSED:
        refuse(l, "pair", "pairing is not open on the device", now);
        break;
    }
    memset(token, 0, sizeof token);
}

bool pclink_full_access(const pclink_t *l)
{
    return l->linked && l->full;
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

/* Telemetry, so it needs no pairing. */
static void on_usage(pclink_t *l, const char *msg, size_t n, uint32_t now)
{
    usage_rec_t u;
    if (!l->linked || !pclink_parse_usage(msg, n, &u)) {
        l->bad_messages++;
        return;
    }
    for (int i = 0; i < USAGE_SERVICES; i++) {
        if (u.answers[i] != 0) {
            LOG_I("refresh of %s answered", usage_name((usage_id_t)i));
        }
        l->answers[i] = (uint8_t)(l->answers[i] + u.answers[i]);
        u.answers[i] = l->answers[i];
    }
    (void)store_publish(l->cfg.store, STORE_USAGE, &u, sizeof u, SRC_LIVE, now);
}

/* The usage record outlives the link, so it says whether the PC is still there. Its age stays. */
static void mark_usage_link(pclink_t *l, uint32_t now)
{
    usage_rec_t u;
    if (store_read(l->cfg.store, STORE_USAGE, &u, sizeof u, now, nullptr) && u.linked != l->linked) {
        u.linked = l->linked;
        (void)store_amend(l->cfg.store, STORE_USAGE, &u, sizeof u);
    }
}

void pclink_request_usage(pclink_t *l, unsigned services)
{
    char     buf[48];
    uint32_t now = l->cfg.clock->now_ms(l->cfg.clock->ctx);
    if (l->linked) {
        LOG_I("refresh of AI usage asked (services %u)", services);
        send_msg(l, pclink_build_refresh(buf, sizeof buf, services), buf, now);
    }
}

static void serve(pclink_t *l);

bool pclink_run(void *self)
{
    pclink_t *l = self;
    serve(l);
    mark_usage_link(l, l->cfg.clock->now_ms(l->cfg.clock->ctx));
    return true;
}

static void serve(pclink_t *l)
{
    const hal_pclink_t *io = l->cfg.io;
    uint32_t            now = l->cfg.clock->now_ms(l->cfg.clock->ctx);

    if (!io->connected(io->ctx)) {
        l->linked = false;
        l->full = false;
        l->was_connected = false;
        return;
    }
    uint32_t session = io->session != nullptr ? io->session(io->ctx) : 0;
    if (!l->was_connected || session != l->session) {
        l->was_connected = true;
        l->session = session;
        l->linked = false;
        l->full = false;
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
            return;
        }
        buf[n] = '\0';
        switch (pclink_msg_type(buf, n)) {
        case PCLINK_MSG_HELLO:
            on_hello(l, buf, n, now);
            break;
        case PCLINK_MSG_PAIR:
            on_pair(l, buf, n, now);
            break;
        case PCLINK_MSG_GET:
            on_get(l, now);
            break;
        case PCLINK_MSG_PATCH:
            on_patch(l, buf, n, now);
            break;
        case PCLINK_MSG_SYS:
            on_sys(l, buf, n, now);
            break;
        case PCLINK_MSG_USAGE:
            on_usage(l, buf, n, now);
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
            return;
        }
    }

    if (l->linked && l->welcome_due) {
        send_welcome(l, now);
    }
    if (l->linked && l->full && l->settings_due && l->cfg.settings != nullptr) {
        send_settings(l, now);
    }
    uint32_t quiet = now - l->last_rx_ms;
    if (quiet > PCLINK_DEAD_AFTER_MS) {
        io->close(io->ctx);
        l->linked = false;
        l->full = false;
    } else if (quiet > PCLINK_PING_AFTER_MS && now - l->last_tx_ms > PCLINK_PING_AFTER_MS) {
        char ping[24];
        send_msg(l, pclink_build_ping(ping, sizeof ping), ping, now);
    }
    return;
}
