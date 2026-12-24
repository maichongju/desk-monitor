#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "hal_sim.h"
#include "system/pclink.h"

#ifndef PROTOCOL_DIR
#error "PROTOCOL_DIR must point at the protocol folder"
#endif

static char   file[4096];
static size_t file_len;

static void load(const char *name)
{
    char path[512];
    snprintf(path, sizeof path, "%s/samples/%s", PROTOCOL_DIR, name);
    FILE *fp = fopen(path, "rb");
    assert(fp != nullptr);
    file_len = fread(file, 1, sizeof file - 1, fp);
    file[file_len] = '\0';
    fclose(fp);
    assert(file_len > 0);
}

static bool near(float a, float b)
{
    return fabsf(a - b) < 0.001f;
}

/* ---- sample files ---- */

static void test_samples(void)
{
    telemetry_t s = {};
    int64_t     seq;

    load("sys-full.json");
    assert(pclink_msg_type(file, file_len) == PCLINK_MSG_SYS);
    assert(pclink_parse_sys(file, file_len, &s, &seq));
    assert(seq == 1042);
    assert(near(s.cpu_usage.v, 57) && near(s.cpu_temp.v, 65) && near(s.cpu_clock.v, 4.8f));
    assert(near(s.cpu_power.v, 88) && near(s.cpu_tdp.v, 125));
    assert(near(s.gpu_usage.v, 92) && near(s.gpu_temp.v, 77) && near(s.gpu_clock.v, 2.4f));
    assert(near(s.vram_used.v, 9.8f) && near(s.vram_total.v, 16));
    assert(strcmp(s.gpu_name, "RTX 4080") == 0);
    assert(near(s.ram_used.v, 14.3f) && near(s.ram_total.v, 32));
    assert(near(s.net_rx.v, 15.0f) && near(s.net_tx.v, 2.3f) && near(s.ping_ms.v, 12));   /* bytes/s -> MB/s */
    assert(strcmp(s.net_name, "Ethernet") == 0);
    assert(s.disk_count == 2 && strcmp(s.disks[1].id, "D:") == 0 && near(s.disks[1].used_pct, 81));
    assert(near(s.disks[0].total_gb, 953));

    /* Minimal: no sensor driver. Everything else is missing, never 0. */
    load("sys-minimal.json");
    assert(pclink_parse_sys(file, file_len, &s, &seq));
    assert(seq == 7);
    assert(near(s.cpu_usage.v, 12.5f) && !s.cpu_temp.valid && !s.cpu_clock.valid && !s.cpu_tdp.valid);
    assert(!s.gpu_usage.valid && !s.vram_total.valid && s.gpu_name[0] == '\0');
    assert(near(s.net_rx.v, 0.42f) && !s.ping_ms.valid && s.net_name[0] == '\0');
    assert(s.disk_count == 1);

    /* No GPU block: the GPU values stay missing, the rest is read. */
    load("sys-no-gpu.json");
    assert(pclink_parse_sys(file, file_len, &s, &seq));
    assert(!s.gpu_usage.valid && !s.gpu_temp.valid && !s.vram_used.valid && s.gpu_name[0] == '\0');
    assert(near(s.cpu_usage.v, 30) && strcmp(s.net_name, "Wi-Fi") == 0);

    /* Bad values are dropped one by one. */
    load("sys-bad-values.json");
    assert(pclink_parse_sys(file, file_len, &s, &seq));
    assert(near(s.cpu_usage.v, 40) && !s.cpu_temp.valid);
    assert(!s.gpu_usage.valid && near(s.gpu_temp.v, 60));
    assert(!s.ram_used.valid && !s.ram_total.valid);
    assert(near(s.net_rx.v, 1.0f));
    assert(s.disk_count == 1 && strcmp(s.disks[0].id, "C:") == 0);

    /* Handshake samples. */
    pclink_hello_t h;
    load("hello.json");
    assert(pclink_msg_type(file, file_len) == PCLINK_MSG_HELLO);
    assert(pclink_parse_hello(file, file_len, &h));
    assert(h.proto == 1 && strcmp(h.pc, "DESKTOP") == 0 && strcmp(h.agent, "0.2.0") == 0);
    assert(strcmp(h.token, "00112233445566778899aabbccddeeff") == 0);
    load("hello-unpaired.json");
    assert(pclink_parse_hello(file, file_len, &h) && h.token[0] == '\0');
    pclink_welcome_t w;
    load("welcome.json");
    assert(pclink_msg_type(file, file_len) == PCLINK_MSG_WELCOME);
    assert(pclink_parse_welcome(file, file_len, &w));
    assert(w.proto == 1 && w.interval_ms == 1000 && strcmp(w.device, "0.1.0") == 0 && w.full);
    load("welcome-telemetry.json");
    assert(pclink_parse_welcome(file, file_len, &w) && !w.full);

    /* Pairing samples. */
    pclink_pair_t p;
    load("pair.json");
    assert(pclink_msg_type(file, file_len) == PCLINK_MSG_PAIR && pclink_parse_pair(file, file_len, &p));
    assert(strcmp(p.code, "040896") == 0 && strcmp(p.pc, "DESKTOP") == 0);   /* the leading zero is kept */
    load("paired.json");
    assert(pclink_msg_type(file, file_len) == PCLINK_MSG_PAIRED);
    char built[160];
    size_t n = pclink_build_paired(built, sizeof built, "00112233445566778899aabbccddeeff", "0.1.0");
    assert(n > 0 && strstr(file, "\"token\": \"00112233445566778899aabbccddeeff\"") != nullptr);   /* same fields as the sample */
    load("error-pair.json");
    assert(pclink_msg_type(file, file_len) == PCLINK_MSG_ERROR && strstr(file, "\"pair\"") != nullptr);

    /* Settings samples: the device's own parts must read what the samples say. */
    load("get.json");
    assert(pclink_msg_type(file, file_len) == PCLINK_MSG_GET);
    load("settings.json");
    assert(pclink_msg_type(file, file_len) == PCLINK_MSG_SETTINGS);
    load("patched.json");
    assert(pclink_msg_type(file, file_len) == PCLINK_MSG_PATCHED);
    n = pclink_build_patched(built, sizeof built, 7, true, nullptr, nullptr);
    assert(n > 0 && strstr(built, "\"id\":7") != nullptr && strstr(built, "\"ok\":true") != nullptr);
    load("patched-error.json");
    assert(pclink_msg_type(file, file_len) == PCLINK_MSG_PATCHED && strstr(file, "\"disp.sleep\"") != nullptr);
    n = pclink_build_patched(built, sizeof built, 8, false, "bad_value", "\"disp.sleep\"");
    assert(n > 0 && strstr(built, "\"error\":\"bad_value\"") != nullptr && strstr(built, "[\"disp.sleep\"]") != nullptr);

    /* patch.json is a body the settings module accepts, applied to a fresh settings object. */
    load("patch.json");
    {
        static hal_sim_kv_t kvs;
        static settings_t   ss;
        hal_sim_kv_open(&kvs, nullptr);
        settings_init(&ss, &kvs.kv);
        json_t body = json_get(json_parse(file, file_len), "settings");
        assert(pclink_msg_type(file, file_len) == PCLINK_MSG_PATCH);
        assert(settings_api_patch(&ss, body.p, body.n, 0, nullptr, 0) == SETTINGS_PATCH_OK);
        int32_t bright = 0;
        assert(settings_get(&ss, "disp.bright", &bright) && bright == 42 && settings_watch_count(&ss) == 2);
    }
}

/* ---- parsing rules ---- */

static void test_parse_rules(void)
{
    telemetry_t s = {};
    int64_t     seq;
    s.received = true;
    s.last_update_ms = 777;
    s.hist.count = 5;

    /* A new sample replaces every value; the bookkeeping stays. */
    const char *a = "{\"t\":\"sys\",\"cpu\":{\"load\":10,\"temp\":50}}";
    assert(pclink_parse_sys(a, strlen(a), &s, &seq));
    assert(seq == -1 && s.cpu_temp.valid);
    const char *b = "{\"t\":\"sys\",\"seq\":3,\"cpu\":{\"load\":20}}";
    assert(pclink_parse_sys(b, strlen(b), &s, &seq));
    assert(seq == 3 && near(s.cpu_usage.v, 20) && !s.cpu_temp.valid);
    assert(s.received && s.last_update_ms == 777 && s.hist.count == 5);

    /* A genuine 0 is a value; a string, null and a wrong type are missing. */
    const char *c = "{\"t\":\"sys\",\"cpu\":{\"load\":0,\"temp\":\"50\"},\"gpu\":{\"load\":null},\"ram\":5}";
    assert(pclink_parse_sys(c, strlen(c), &s, &seq));
    assert(s.cpu_usage.valid && s.cpu_usage.v == 0.0f && !s.cpu_temp.valid && !s.gpu_usage.valid);
    assert(!s.ram_used.valid);

    /* Open lower bounds: a total or TDP of 0 is not a value. */
    const char *d = "{\"t\":\"sys\",\"cpu\":{\"tdp_w\":0},\"ram\":{\"used_gb\":0,\"total_gb\":0}}";
    assert(pclink_parse_sys(d, strlen(d), &s, &seq));
    assert(!s.cpu_tdp.valid && s.ram_used.valid && !s.ram_total.valid);

    /* VRAM above its total drops both. */
    const char *e = "{\"t\":\"sys\",\"gpu\":{\"vram_used_gb\":20,\"vram_total_gb\":16}}";
    assert(pclink_parse_sys(e, strlen(e), &s, &seq));
    assert(!s.vram_used.valid && !s.vram_total.valid);

    /* More than eight drives: the first eight. An entry without a field is skipped. */
    char big[1024] = "{\"t\":\"sys\",\"disks\":[{\"id\":\"X:\",\"used_pct\":1}";
    for (int i = 0; i < 10; i++) {
        size_t n = strlen(big);
        snprintf(big + n, sizeof big - n, ",{\"id\":\"%c:\",\"used_pct\":%d,\"total_gb\":100}", 'A' + i, i);
    }
    strcat(big, "]}");
    assert(pclink_parse_sys(big, strlen(big), &s, &seq));
    assert(s.disk_count == TELEMETRY_DISKS_MAX && strcmp(s.disks[0].id, "A:") == 0);

    /* Unknown fields and a long name are harmless. */
    const char *f = "{\"t\":\"sys\",\"future\":[1,2],\"gpu\":{\"name\":\"0123456789012345678901234567890123456789\"}}";
    assert(pclink_parse_sys(f, strlen(f), &s, &seq));
    assert(strlen(s.gpu_name) == TELEMETRY_NAME_MAX - 1);

    /* Unusable as a whole: nothing is touched. */
    telemetry_t before = s;
    const char *bad[] = {"", "[]", "5", "{\"t\":\"hello\"}", "{\"cpu\":{}}", "{\"t\":1}", "not json"};
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        assert(!pclink_parse_sys(bad[i], strlen(bad[i]), &s, &seq));
        assert(memcmp(&s, &before, sizeof s) == 0);
    }

    /* Message types. */
    assert(pclink_msg_type("{\"t\":\"ping\"}", 12) == PCLINK_MSG_PING);
    assert(pclink_msg_type("{\"t\":\"settings\"}", 16) == PCLINK_MSG_SETTINGS);
    assert(pclink_msg_type("{\"t\":\"get\"}", 11) == PCLINK_MSG_GET);
    assert(pclink_msg_type("{\"t\":\"patch\"}", 13) == PCLINK_MSG_PATCH);
    assert(pclink_msg_type("{\"t\":\"patched\"}", 15) == PCLINK_MSG_PATCHED);
    assert(pclink_msg_type("{\"t\":\"reboot\"}", 14) == PCLINK_MSG_UNKNOWN);
    assert(pclink_msg_type("junk", 4) == PCLINK_MSG_UNKNOWN);
}

static void test_builders(void)
{
    char buf[256];
    pclink_hello_t h = {.proto = 1};
    snprintf(h.agent, sizeof h.agent, "0.1");
    snprintf(h.pc, sizeof h.pc, "MY \"PC\"");
    snprintf(h.token, sizeof h.token, "tok\\en");
    size_t n = pclink_build_hello(buf, sizeof buf, &h);
    assert(n > 0 && n == strlen(buf));
    pclink_hello_t back;
    assert(pclink_parse_hello(buf, n, &back));
    assert(strcmp(back.token, "tok\\en") == 0);   /* the reader keeps the letter after a backslash */
    assert(pclink_build_hello(buf, 10, &h) == 0);
    /* The token is optional (v1 has no login): a hello without one is a good hello, with an empty token. */
    const char *bare = "{\"t\":\"hello\",\"proto\":1,\"agent\":\"a\",\"pc\":\"BOX\"}";
    assert(pclink_parse_hello(bare, strlen(bare), &back) && back.proto == 1 && back.token[0] == '\0' && strcmp(back.pc, "BOX") == 0);

    pclink_welcome_t w = {.proto = 1, .interval_ms = 0};
    snprintf(w.device, sizeof w.device, "1.2.3");
    n = pclink_build_welcome(buf, sizeof buf, &w);
    pclink_welcome_t wb;
    assert(n > 0 && pclink_parse_welcome(buf, n, &wb) && wb.interval_ms == 0 && strcmp(wb.device, "1.2.3") == 0 && !wb.full);
    assert(strstr(buf, "\"access\":\"telemetry\"") != nullptr);
    w.full = true;
    n = pclink_build_welcome(buf, sizeof buf, &w);
    assert(strstr(buf, "\"access\":\"full\"") != nullptr && pclink_parse_welcome(buf, n, &wb) && wb.full);
    /* A welcome from a device that predates access levels, or with an unknown one, is telemetry only. */
    const char *old = "{\"t\":\"welcome\",\"proto\":1,\"device\":\"1.0\",\"interval_ms\":1000}";
    assert(pclink_parse_welcome(old, strlen(old), &wb) && !wb.full);
    const char *odd = "{\"t\":\"welcome\",\"proto\":1,\"interval_ms\":1000,\"access\":\"root\"}";
    assert(pclink_parse_welcome(odd, strlen(odd), &wb) && !wb.full);

    /* pair and paired. */
    pclink_pair_t pr = {};
    snprintf(pr.code, sizeof pr.code, "123456");
    snprintf(pr.pc, sizeof pr.pc, "MY \"PC\"");
    n = pclink_build_pair(buf, sizeof buf, &pr);
    pclink_pair_t prb;
    assert(n > 0 && pclink_msg_type(buf, n) == PCLINK_MSG_PAIR && pclink_parse_pair(buf, n, &prb));
    assert(strcmp(prb.code, "123456") == 0 && strcmp(prb.pc, "MY \"PC\"") == 0);
    const char *nocode = "{\"t\":\"pair\",\"pc\":\"BOX\"}";
    assert(!pclink_parse_pair(nocode, strlen(nocode), &prb));
    const char *numcode = "{\"t\":\"pair\",\"code\":123456}";
    assert(!pclink_parse_pair(numcode, strlen(numcode), &prb));   /* the code is text: leading zeros matter */
    const char *longcode = "{\"t\":\"pair\",\"code\":\"123456789012345678901234567890\"}";
    assert(pclink_parse_pair(longcode, strlen(longcode), &prb) && strlen(prb.code) == sizeof prb.code - 1);
    n = pclink_build_paired(buf, sizeof buf, "00112233445566778899aabbccddeeff", "9.9");
    assert(pclink_msg_type(buf, n) == PCLINK_MSG_PAIRED);
    assert(strcmp(buf, "{\"t\":\"paired\",\"token\":\"00112233445566778899aabbccddeeff\",\"device\":\"9.9\"}") == 0);

    n = pclink_build_error(buf, sizeof buf, "auth", "wrong token");
    assert(pclink_msg_type(buf, n) == PCLINK_MSG_ERROR);
    n = pclink_build_ping(buf, sizeof buf);
    assert(pclink_msg_type(buf, n) == PCLINK_MSG_PING);
    n = pclink_build_pong(buf, sizeof buf);
    assert(pclink_msg_type(buf, n) == PCLINK_MSG_PONG);
}

/* ---- history ---- */

static void test_history(void)
{
    sys_history_t h = {};
    telemetry_t   s = {};
    float         v;
    assert(!sys_history_get(&h, SYS_SERIES_CPU, 0, &v));

    for (int i = 0; i < 70; i++) {
        opt_f32_set(&s.cpu_usage, (float)i);
        if (i == 65) {
            opt_f32_clear(&s.gpu_usage);
        } else {
            opt_f32_set(&s.gpu_usage, 50);
        }
        if (i == 65) {
            opt_f32_clear(&s.ram_used);   /* memory missing: a gap */
        } else {
            opt_f32_set(&s.ram_used, 8);
        }
        opt_f32_set(&s.ram_total, 32);
        sys_history_push(&h, &s);
    }
    assert(sys_history_get(&h, SYS_SERIES_MEM, 54, &v) && near(v, 25));   /* percent in use */
    assert(!sys_history_get(&h, SYS_SERIES_MEM, 55, &v));
    assert(h.count == SYS_HISTORY_LEN);
    assert(sys_history_get(&h, SYS_SERIES_CPU, 0, &v) && near(v, 10));    /* oldest held */
    assert(sys_history_get(&h, SYS_SERIES_CPU, 59, &v) && near(v, 69));   /* newest */
    assert(!sys_history_get(&h, SYS_SERIES_CPU, 60, &v));
    assert(!sys_history_get(&h, SYS_SERIES_GPU, 55, &v));                  /* the gap */
    assert(sys_history_get(&h, SYS_SERIES_GPU, 54, &v));
    assert(!sys_history_get(&h, SYS_SERIES_DOWN, 59, &v));                 /* never valid */
}

/* ---- the session, against a scripted transport ---- */

#define QMAX 16

typedef struct {
    bool connected, closed;
    char in[QMAX][PCLINK_MAX_MSG + 8];
    size_t in_len[QMAX];
    int  in_head, in_tail;
    char out[QMAX][4096];   /* a settings message is a few KB */
    int  out_n;
    uint32_t now;
    uint32_t session;
} fake_t;

static bool f_connected(void *c) { return ((fake_t *)c)->connected; }

static size_t f_recv(void *c, char *buf, size_t cap)
{
    fake_t *f = c;
    if (f->in_head == f->in_tail) {
        return 0;
    }
    size_t n = f->in_len[f->in_head];
    if (n > cap) {
        n = cap;
    }
    memcpy(buf, f->in[f->in_head], n);
    f->in_head = (f->in_head + 1) % QMAX;
    return n;
}

static bool f_send(void *c, const char *m, size_t len)
{
    fake_t *f = c;
    if (!f->connected || f->out_n >= QMAX) {
        return false;
    }
    snprintf(f->out[f->out_n++], sizeof f->out[0], "%.*s", (int)len, m);
    return true;
}

static void f_close(void *c)
{
    fake_t *f = c;
    f->closed = true;
    f->connected = false;
}

static uint32_t f_session(void *c) { return ((fake_t *)c)->session; }

static uint32_t f_now(void *c) { return ((fake_t *)c)->now; }

static void push(fake_t *f, const char *msg)
{
    size_t n = strlen(msg);
    memcpy(f->in[f->in_tail], msg, n);
    f->in_len[f->in_tail] = n;
    f->in_tail = (f->in_tail + 1) % QMAX;
}

static bool only_good(void *user, const char *token) { (void)user; return strcmp(token, "good") == 0; }

static void setup(fake_t *f, hal_pclink_t *io, hal_clock_t *clk, store_t *st, telemetry_t *body, pclink_t *l,
                  pclink_verify_fn_t verify)
{
    *f = (fake_t){.connected = true};
    *io = (hal_pclink_t){.ctx = f, .connected = f_connected, .recv = f_recv, .send = f_send, .close = f_close,
                         .session = f_session};
    *clk = (hal_clock_t){.ctx = f, .now_ms = f_now};
    store_init(st, nullptr);
    assert(store_bind(st, STORE_SYS, body, sizeof *body, TELEMETRY_STALE_AFTER_MS));
    pclink_init(l, &(pclink_cfg_t){.io = io, .clock = clk, .store = st, .device_version = "9.9", .verify = verify});
}

/* AI usage: the samples, and what is left out of a bad one. Sent after hello, without a token, it reaches the store. */
static void test_usage(void)
{
    usage_rec_t u = {};
    load("usage.json");
    assert(pclink_msg_type(file, file_len) == PCLINK_MSG_USAGE);
    assert(pclink_parse_usage(file, file_len, &u));
    assert(u.sent_at == 1'800'000'000 && usage_count(&u) == 2);
    const usage_service_t *c = &u.service[USAGE_CLAUDE], *x = &u.service[USAGE_CODEX];
    assert(c->read_at == 1'799'999'940 && c->session.pct == 12 && c->session.resets_at == 1'800'012'000);
    assert(c->week.pct == 50 && x->session.pct == 7 && x->week.pct == 33 && x->week.resets_at == 1'800'400'000);

    load("usage-one.json");
    assert(pclink_parse_usage(file, file_len, &u));
    assert(usage_count(&u) == 1 && !u.service[USAGE_CODEX].have);   /* replaced, not merged */
    assert(c->session.have && c->session.pct == 0 && c->session.resets_at == 0 && c->week.pct == 100);

    load("usage-bad-values.json");
    assert(pclink_parse_usage(file, file_len, &u));
    assert(!c->session.have && c->week.have && c->week.pct == 50 && c->week.resets_at == 0);
    assert(!u.service[USAGE_CODEX].have);

    static const char *const BAD[] = {"", "x", "{\"t\":\"usage\"}", "{\"t\":\"usage\",\"now\":5}",
                                      "{\"t\":\"sys\",\"now\":1800000000}", "{\"t\":\"usage\",\"now\":\"1800000000\"}"};
    u.sent_at = 123;
    for (size_t i = 0; i < sizeof BAD / sizeof BAD[0]; i++) {
        assert(!pclink_parse_usage(BAD[i], strlen(BAD[i]), &u) && u.sent_at == 123);
    }
    static const char EMPTY[] = "{\"t\":\"usage\",\"now\":1800000000,\"claude\":{\"read_at\":1800000000},\"codex\":7}";
    assert(pclink_parse_usage(EMPTY, sizeof EMPTY - 1, &u) && usage_count(&u) == 0);

    static fake_t f;
    static hal_pclink_t io;
    static hal_clock_t clk;
    static store_t st;
    static telemetry_t body;
    static usage_rec_t slot, got;
    static pclink_t l;
    setup(&f, &io, &clk, &st, &body, &l, only_good);
    assert(store_bind(&st, STORE_USAGE, &slot, sizeof slot, 600'000));
    load("usage.json");
    push(&f, file);
    assert(pclink_run(&l));
    store_info_t info;
    assert(!store_read(&st, STORE_USAGE, &got, sizeof got, 0, &info));   /* not before hello */
    push(&f, "{\"t\":\"hello\",\"proto\":1}");
    push(&f, file);
    assert(pclink_run(&l));
    assert(store_read(&st, STORE_USAGE, &got, sizeof got, 0, &info) && usage_count(&got) == 2);
    assert(got.linked && got.status[USAGE_CLAUDE] == USAGE_STATUS_UNKNOWN && got.answers[USAGE_CLAUDE] == 0);

    /* A refresh goes to the agent; each message that answers one is counted. */
    f.out_n = 0;
    pclink_request_usage(&l, 1u << USAGE_CODEX);
    pclink_request_usage(&l, 3);
    pclink_request_usage(&l, 0);
    assert(f.out_n == 2 && strcmp(f.out[0], "{\"t\":\"refresh\",\"service\":\"codex\"}") == 0);
    assert(strcmp(f.out[1], "{\"t\":\"refresh\"}") == 0 && pclink_msg_type(f.out[1], strlen(f.out[1])) == PCLINK_MSG_REFRESH);
    load("usage-status.json");
    for (int i = 1; i <= 2; i++) {
        push(&f, file);
        assert(pclink_run(&l));
        assert(store_read(&st, STORE_USAGE, &got, sizeof got, 0, &info));
        assert(got.answers[USAGE_CLAUDE] == i && got.answers[USAGE_CODEX] == 0 && usage_count(&got) == 1);
        assert(got.status[USAGE_CLAUDE] == USAGE_STATUS_PROBLEM && got.status[USAGE_CODEX] == USAGE_STATUS_DOWN);
    }
    static const char ODD[] = "{\"t\":\"usage\",\"now\":1800000000,\"status\":{\"claude\":\"fine\",\"codex\":3},\"answers\":\"claude\"}";
    assert(pclink_parse_usage(ODD, sizeof ODD - 1, &u));
    assert(u.status[0] == USAGE_STATUS_UNKNOWN && u.status[1] == USAGE_STATUS_UNKNOWN && u.answers[0] == 0);

    /* The PC goes: the numbers stay and keep their age, but nothing can be asked and no status holds. */
    uint16_t version = info.version;
    f.connected = false;
    f.now = 5000;
    assert(pclink_run(&l));
    assert(store_read(&st, STORE_USAGE, &got, sizeof got, 5000, &info));
    assert(!got.linked && info.version != version && info.age_ms == 5000 && usage_count(&got) == 1);
    assert(usage_status(&got, USAGE_CLAUDE, info.age_ms) == USAGE_STATUS_UNKNOWN);
    f.out_n = 0;
    pclink_request_usage(&l, 1);
    assert(f.out_n == 0);
}

static void test_session(void)
{
    static fake_t f;
    static hal_pclink_t io;
    static hal_clock_t clk;
    static store_t st;
    static telemetry_t body, got;
    static pclink_t l;
    store_info_t info;

    /* Handshake, then samples reach the store. */
    setup(&f, &io, &clk, &st, &body, &l, only_good);
    f.now = 1000;
    push(&f, "{\"t\":\"hello\",\"proto\":1,\"agent\":\"a\",\"pc\":\"BOX\",\"token\":\"good\"}");
    push(&f, "{\"t\":\"sys\",\"seq\":1,\"cpu\":{\"load\":33},\"net\":{\"down_bytes_s\":2000000}}");
    assert(pclink_run(&l));
    assert(l.linked && strcmp(l.pc_name, "BOX") == 0);
    assert(f.out_n == 1 && pclink_msg_type(f.out[0], strlen(f.out[0])) == PCLINK_MSG_WELCOME);
    pclink_welcome_t w;
    assert(pclink_parse_welcome(f.out[0], strlen(f.out[0]), &w) && w.interval_ms == 1000 && strcmp(w.device, "9.9") == 0);
    assert(w.full && pclink_full_access(&l));   /* a token that verified */
    assert(store_read(&st, STORE_SYS, &got, sizeof got, 1000, &info));
    assert(info.src == SRC_LIVE && info.freshness == REC_FRESH);
    assert(near(got.cpu_usage.v, 33) && near(got.net_rx.v, 2.0f) && got.received && got.last_update_ms == 1000);
    assert(got.hist.count == 1);

    /* Samples before hello are not trusted; a second sample builds history and counts a lost one. */
    f.now = 2000;
    push(&f, "{\"t\":\"sys\",\"seq\":3,\"cpu\":{\"load\":44}}");
    assert(pclink_run(&l));
    assert(l.samples == 2 && l.lost_samples == 1);
    assert(store_read(&st, STORE_SYS, &got, sizeof got, 2000, &info) && got.hist.count == 2);
    float v;
    assert(sys_history_get(&got.hist, SYS_SERIES_CPU, 0, &v) && near(v, 33));
    assert(sys_history_get(&got.hist, SYS_SERIES_CPU, 1, &v) && near(v, 44));
    assert(!got.net_rx.valid);   /* the second sample had none */

    /* A new interval is sent to the agent. */
    f.out_n = 0;
    pclink_set_interval(&l, 0);
    assert(pclink_run(&l));
    assert(f.out_n == 1 && pclink_parse_welcome(f.out[0], strlen(f.out[0]), &w) && w.interval_ms == 0);

    /* Ping is answered. */
    f.out_n = 0;
    push(&f, "{\"t\":\"ping\"}");
    assert(pclink_run(&l));
    assert(f.out_n == 1 && pclink_msg_type(f.out[0], strlen(f.out[0])) == PCLINK_MSG_PONG);

    /* Silence: a ping after 10 s, the link closed after 15 s. The record just goes stale on its own. */
    f.out_n = 0;
    f.now = 2000 + 10'500;
    assert(pclink_run(&l));
    assert(f.out_n == 1 && pclink_msg_type(f.out[0], strlen(f.out[0])) == PCLINK_MSG_PING && !f.closed);
    f.now = 2000 + 15'500;
    assert(pclink_run(&l));
    assert(f.closed && !l.linked);
    assert(store_read(&st, STORE_SYS, &got, sizeof got, f.now, &info) && info.freshness != REC_FRESH);

    /* Reconnect: a new session needs a new hello, and the history carries on. */
    f.connected = true;
    f.closed = false;
    f.now = 30'000;
    push(&f, "{\"t\":\"sys\",\"cpu\":{\"load\":1}}");
    assert(pclink_run(&l));
    assert(!l.linked && l.bad_messages > 0);
    push(&f, "{\"t\":\"hello\",\"proto\":1,\"token\":\"good\"}");
    push(&f, "{\"t\":\"sys\",\"seq\":0,\"cpu\":{\"load\":55}}");
    assert(pclink_run(&l));
    assert(l.linked && l.cur.hist.count == 3 && l.lost_samples == 1);

    /* A new connection that takes the old one's place is a new session: what was proved on the old one is gone. */
    setup(&f, &io, &clk, &st, &body, &l, only_good);
    push(&f, "{\"t\":\"hello\",\"proto\":1,\"token\":\"good\"}");
    assert(pclink_run(&l) && l.linked && pclink_full_access(&l));
    f.session++;
    assert(pclink_run(&l) && !l.linked && !pclink_full_access(&l));
    push(&f, "{\"t\":\"hello\",\"proto\":1}");
    assert(pclink_run(&l) && l.linked && !pclink_full_access(&l));

    /* Wrong token: an error, then the link is closed. Nothing is published. */
    setup(&f, &io, &clk, &st, &body, &l, only_good);
    push(&f, "{\"t\":\"hello\",\"proto\":1,\"token\":\"bad\"}");
    push(&f, "{\"t\":\"sys\",\"cpu\":{\"load\":9}}");
    assert(pclink_run(&l));
    assert(f.closed && !l.linked && f.out_n == 1);
    assert(strstr(f.out[0], "\"auth\"") != nullptr);
    assert(!store_read(&st, STORE_SYS, &got, sizeof got, 0, &info) && info.src == SRC_NONE);

    /* Wrong version, then the older one is accepted. */
    setup(&f, &io, &clk, &st, &body, &l, nullptr);
    push(&f, "{\"t\":\"hello\",\"proto\":7,\"token\":\"x\"}");
    assert(pclink_run(&l));
    assert(f.closed && strstr(f.out[0], "\"proto\"") != nullptr);
    setup(&f, &io, &clk, &st, &body, &l, nullptr);
    push(&f, "{\"t\":\"hello\",\"proto\":0,\"token\":\"x\"}");
    assert(pclink_run(&l));
    assert(l.linked);

    /* A message over the limit closes the link. */
    setup(&f, &io, &clk, &st, &body, &l, nullptr);
    f.in_len[0] = PCLINK_MAX_MSG + 1;
    memset(f.in[0], 'x', PCLINK_MAX_MSG + 1);
    f.in_tail = 1;
    assert(pclink_run(&l));
    assert(f.closed);

    /* Nobody connected: nothing happens, and the job still reports success. */
    setup(&f, &io, &clk, &st, &body, &l, nullptr);
    f.connected = false;
    assert(pclink_run(&l) && !l.linked && f.out_n == 0);
}

/* ---- access levels and pairing ---- */

static pairing_result_t g_pair_answer;
static char             g_pair_code[16], g_pair_pc[32];
static int              g_pair_calls;

static pairing_result_t fake_pair(void *user, const char *code, const char *pc, char *token, size_t cap)
{
    (void)user;
    g_pair_calls++;
    snprintf(g_pair_code, sizeof g_pair_code, "%s", code);
    snprintf(g_pair_pc, sizeof g_pair_pc, "%s", pc);
    if (g_pair_answer == PAIRING_OK) {
        snprintf(token, cap, "00112233445566778899aabbccddeeff");
    }
    return g_pair_answer;
}

static void test_access_and_pairing(void)
{
    static fake_t f;
    static hal_pclink_t io;
    static hal_clock_t clk;
    static store_t st;
    static telemetry_t body;
    static pclink_t l;
    pclink_welcome_t w;

    /* No token: linked with telemetry access, and samples are taken. */
    setup(&f, &io, &clk, &st, &body, &l, only_good);
    push(&f, "{\"t\":\"hello\",\"proto\":1,\"agent\":\"a\",\"pc\":\"BOX\"}");
    push(&f, "{\"t\":\"sys\",\"cpu\":{\"load\":12}}");
    assert(pclink_run(&l));
    assert(l.linked && !l.full && !pclink_full_access(&l) && !f.closed);
    assert(pclink_parse_welcome(f.out[0], strlen(f.out[0]), &w) && !w.full && l.samples == 1);

    /* An empty token is the same as none. */
    setup(&f, &io, &clk, &st, &body, &l, only_good);
    push(&f, "{\"t\":\"hello\",\"proto\":1,\"token\":\"\"}");
    assert(pclink_run(&l) && l.linked && !l.full);

    /* A token with no way to check it (verify not set): linked, but never full access. */
    setup(&f, &io, &clk, &st, &body, &l, nullptr);
    push(&f, "{\"t\":\"hello\",\"proto\":1,\"token\":\"anything\"}");
    assert(pclink_run(&l) && l.linked && !l.full);

    /* A stale token is refused, not quietly downgraded, so the agent can say it needs pairing again. */
    setup(&f, &io, &clk, &st, &body, &l, only_good);
    push(&f, "{\"t\":\"hello\",\"proto\":1,\"token\":\"stale\"}");
    assert(pclink_run(&l) && f.closed && !l.linked && strstr(f.out[0], "\"auth\"") != nullptr);

    /* Full access ends with the link. */
    setup(&f, &io, &clk, &st, &body, &l, only_good);
    f.now = 100;
    push(&f, "{\"t\":\"hello\",\"proto\":1,\"token\":\"good\"}");
    assert(pclink_run(&l) && pclink_full_access(&l));
    f.connected = false;
    assert(pclink_run(&l) && !pclink_full_access(&l));
    f.connected = true;
    push(&f, "{\"t\":\"hello\",\"proto\":1}");
    assert(pclink_run(&l) && l.linked && !pclink_full_access(&l));   /* the next session starts without it */

    /* Pairing, right code: `paired` carries the token, then the device closes. */
    setup(&f, &io, &clk, &st, &body, &l, only_good);
    l.cfg.pair = fake_pair;
    g_pair_answer = PAIRING_OK;
    g_pair_calls = 0;
    push(&f, "{\"t\":\"pair\",\"code\":\"123456\",\"pc\":\"OFFICE\"}");
    assert(pclink_run(&l));
    assert(g_pair_calls == 1 && strcmp(g_pair_code, "123456") == 0 && strcmp(g_pair_pc, "OFFICE") == 0);
    assert(f.out_n == 1 && pclink_msg_type(f.out[0], strlen(f.out[0])) == PCLINK_MSG_PAIRED);
    assert(strstr(f.out[0], "00112233445566778899aabbccddeeff") != nullptr && strstr(f.out[0], "\"9.9\"") != nullptr);
    assert(f.closed && !l.linked);

    /* Pairing, wrong code, and no window open: an error and a closed link, never a token. */
    for (int k = 0; k < 2; k++) {
        setup(&f, &io, &clk, &st, &body, &l, only_good);
        l.cfg.pair = fake_pair;
        g_pair_answer = k == 0 ? PAIRING_WRONG : PAIRING_CLOSED;
        push(&f, "{\"t\":\"pair\",\"code\":\"000000\",\"pc\":\"X\"}");
        assert(pclink_run(&l));
        assert(f.out_n == 1 && pclink_msg_type(f.out[0], strlen(f.out[0])) == PCLINK_MSG_ERROR);
        assert(strstr(f.out[0], "\"pair\"") != nullptr && strstr(f.out[0], "token") == nullptr);
        assert(f.closed && !l.linked && !l.full);
    }

    /* A pair message after hello, a pair with no code, and pairing not offered at all: all refused. */
    setup(&f, &io, &clk, &st, &body, &l, only_good);
    l.cfg.pair = fake_pair;
    g_pair_answer = PAIRING_OK;
    g_pair_calls = 0;
    push(&f, "{\"t\":\"hello\",\"proto\":1}");
    push(&f, "{\"t\":\"pair\",\"code\":\"123456\"}");
    assert(pclink_run(&l));
    assert(g_pair_calls == 0 && f.closed);
    setup(&f, &io, &clk, &st, &body, &l, only_good);
    l.cfg.pair = fake_pair;
    push(&f, "{\"t\":\"pair\"}");
    assert(pclink_run(&l) && g_pair_calls == 0 && f.closed);
    setup(&f, &io, &clk, &st, &body, &l, only_good);
    push(&f, "{\"t\":\"pair\",\"code\":\"123456\"}");
    assert(pclink_run(&l) && f.closed && f.out_n == 1 && strstr(f.out[0], "\"proto\"") != nullptr);
}

/* ---- settings over the link ---- */

#include "hal_sim.h"

static hal_sim_kv_t  g_kv;
static settings_t    g_settings;

/* A session whose pclink also has settings, with the token "good" paired. */
static void setup_settings(fake_t *f, hal_pclink_t *io, hal_clock_t *clk, store_t *st, telemetry_t *body, pclink_t *l,
                           bool with_settings)
{
    setup(f, io, clk, st, body, l, only_good);
    hal_sim_kv_open(&g_kv, nullptr);
    settings_init(&g_settings, &g_kv.kv);
    pclink_init(l, &(pclink_cfg_t){.io = io, .clock = clk, .store = st, .device_version = "9.9", .verify = only_good,
                                   .settings = with_settings ? &g_settings : nullptr});
}

static int32_t setting(const char *key)
{
    int32_t v = -1;
    assert(settings_get(&g_settings, key, &v));
    return v;
}

static bool is(const char *msg, const char *type)
{
    return pclink_msg_type(msg, strlen(msg)) == (!strcmp(type, "settings") ? PCLINK_MSG_SETTINGS : PCLINK_MSG_PATCHED);
}

static void test_settings_messages(void)
{
    static fake_t f;
    static hal_pclink_t io;
    static hal_clock_t clk;
    static store_t st;
    static telemetry_t body;
    static pclink_t l;
    const char *hello_full = "{\"t\":\"hello\",\"proto\":1,\"token\":\"good\"}";

    /* A paired agent gets the settings right after welcome, in the same run. */
    setup_settings(&f, &io, &clk, &st, &body, &l, true);
    push(&f, hello_full);
    assert(pclink_run(&l) && f.out_n == 2);
    assert(pclink_msg_type(f.out[0], strlen(f.out[0])) == PCLINK_MSG_WELCOME && is(f.out[1], "settings"));
    assert(strstr(f.out[1], "\"disp.bright\":80") != nullptr && strstr(f.out[1], "\"limits\"") != nullptr);
    assert(strlen(f.out[1]) < PCLINK_MAX_MSG);
    assert(!l.settings_due);

    /* A patch is answered with the agent's id, then the new state follows; the device really changed. */
    f.out_n = 0;
    push(&f, "{\"t\":\"patch\",\"id\":7,\"settings\":{\"disp.bright\":42,\"u.temp\":2}}");
    assert(pclink_run(&l) && f.out_n == 2);
    assert(is(f.out[0], "patched") && strcmp(f.out[0], "{\"t\":\"patched\",\"id\":7,\"ok\":true}") == 0);
    assert(is(f.out[1], "settings") && strstr(f.out[1], "\"disp.bright\":42") != nullptr);
    assert(setting("disp.bright") == 42 && setting("u.temp") == 2);

    /* One bad member: nothing changes, the answer names it, and no settings message is sent. */
    f.out_n = 0;
    push(&f, "{\"t\":\"patch\",\"id\":8,\"settings\":{\"disp.bright\":10,\"nope\":1}}");
    assert(pclink_run(&l) && f.out_n == 1);
    assert(strcmp(f.out[0], "{\"t\":\"patched\",\"id\":8,\"ok\":false,\"error\":\"bad_value\",\"keys\":[\"nope\"]}") == 0);
    assert(setting("disp.bright") == 42);

    /* The other failures, and an id is optional. */
    f.out_n = 0;
    push(&f, "{\"t\":\"patch\",\"id\":9,\"settings\":{}}");
    push(&f, "{\"t\":\"patch\",\"id\":10}");
    push(&f, "{\"t\":\"patch\",\"settings\":{\"disp.bright\":99999}}");
    push(&f, "{\"t\":\"patch\",\"id\":-3,\"settings\":{\"disp.bright\":50}}");
    assert(pclink_run(&l));
    assert(strcmp(f.out[0], "{\"t\":\"patched\",\"id\":9,\"ok\":false,\"error\":\"empty\"}") == 0);
    assert(strcmp(f.out[1], "{\"t\":\"patched\",\"id\":10,\"ok\":false,\"error\":\"bad_json\"}") == 0);
    assert(strcmp(f.out[2], "{\"t\":\"patched\",\"ok\":false,\"error\":\"bad_value\",\"keys\":[\"disp.bright\"]}") == 0);
    assert(strcmp(f.out[3], "{\"t\":\"patched\",\"ok\":true}") == 0 && setting("disp.bright") == 50);   /* a negative id counts as none */
    assert(f.out_n == 5 && is(f.out[4], "settings"));

    /* `get` asks for the state again. */
    f.out_n = 0;
    push(&f, "{\"t\":\"get\"}");
    assert(pclink_run(&l) && f.out_n == 1 && is(f.out[0], "settings"));

    /* A change made on the device reaches the agent; a burst of changes is one message. */
    f.out_n = 0;
    assert(settings_set(&g_settings, "disp.bright", 61, 1) == SET_OK && settings_set(&g_settings, "u.wind", 1, 1) == SET_OK);
    assert(l.settings_due);
    assert(pclink_run(&l) && f.out_n == 1 && strstr(f.out[0], "\"disp.bright\":61") != nullptr && strstr(f.out[0], "\"u.wind\":1") != nullptr);
    f.out_n = 0;
    assert(pclink_run(&l) && f.out_n == 0);   /* nothing more until something changes */

    /* The patch changing nothing still gets the state back. */
    push(&f, "{\"t\":\"patch\",\"id\":1,\"settings\":{\"disp.bright\":61}}");
    assert(pclink_run(&l) && f.out_n == 2 && is(f.out[1], "settings"));

    /* A telemetry-only agent: no settings sent, a patch is refused but the link stays and samples still count. */
    setup_settings(&f, &io, &clk, &st, &body, &l, true);
    push(&f, "{\"t\":\"hello\",\"proto\":1}");
    assert(pclink_run(&l) && f.out_n == 1 && !l.settings_due);
    f.out_n = 0;
    push(&f, "{\"t\":\"patch\",\"id\":4,\"settings\":{\"disp.bright\":10}}");
    push(&f, "{\"t\":\"get\"}");
    push(&f, "{\"t\":\"sys\",\"cpu\":{\"load\":5}}");
    assert(pclink_run(&l));
    assert(f.out_n == 1 && strcmp(f.out[0], "{\"t\":\"patched\",\"id\":4,\"ok\":false,\"error\":\"not_paired\"}") == 0);
    assert(setting("disp.bright") == 80 && !f.closed && l.linked && l.samples == 1);
    settings_set(&g_settings, "disp.bright", 70, 1);   /* a device-side change is not sent to an unpaired agent either */
    f.out_n = 0;
    assert(pclink_run(&l) && f.out_n == 0);

    /* Before hello a patch or get is a stray message. */
    setup_settings(&f, &io, &clk, &st, &body, &l, true);
    push(&f, "{\"t\":\"patch\",\"settings\":{\"disp.bright\":10}}");
    push(&f, "{\"t\":\"get\"}");
    assert(pclink_run(&l) && f.out_n == 0 && l.bad_messages == 2 && setting("disp.bright") == 80);

    /* No settings given to pclink: a paired agent can link, but a patch is unsupported and nothing is sent. */
    setup_settings(&f, &io, &clk, &st, &body, &l, false);
    push(&f, hello_full);
    assert(pclink_run(&l) && f.out_n == 1 && l.full);
    f.out_n = 0;
    push(&f, "{\"t\":\"patch\",\"id\":2,\"settings\":{\"disp.bright\":10}}");
    push(&f, "{\"t\":\"get\"}");
    assert(pclink_run(&l) && f.out_n == 1 && strstr(f.out[0], "\"unsupported\"") != nullptr);

    /* A new link starts with a fresh state of "due": a change while nobody was linked is not replayed as a diff, the
     * agent just receives the whole state on welcome. */
    setup_settings(&f, &io, &clk, &st, &body, &l, true);
    settings_set(&g_settings, "disp.bright", 33, 1);
    push(&f, hello_full);
    assert(pclink_run(&l) && f.out_n == 2 && strstr(f.out[1], "\"disp.bright\":33") != nullptr);

    /* The builder: id and keys are optional, a failure without a code is still well formed. */
    char buf[200];
    size_t n = pclink_build_patched(buf, sizeof buf, -1, false, "bad_value", "\"a\",\"b\"");
    assert(strcmp(buf, "{\"t\":\"patched\",\"ok\":false,\"error\":\"bad_value\",\"keys\":[\"a\",\"b\"]}") == 0 && n == strlen(buf));
    assert(pclink_build_patched(buf, 10, 5, true, nullptr, nullptr) == 0);
    n = pclink_build_patched(buf, sizeof buf, 0, true, nullptr, nullptr);
    assert(strcmp(buf, "{\"t\":\"patched\",\"id\":0,\"ok\":true}") == 0 && n == strlen(buf));
}

int main(void)
{
    test_samples();
    test_parse_rules();
    test_builders();
    test_history();
    test_session();
    test_usage();
    test_access_and_pairing();
    test_settings_messages();
    puts("test_pclink: ok");
    return 0;
}
