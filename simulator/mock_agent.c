#include "mock_agent.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "system/pclink.h"

constexpr uint32_t SLOW_INTERVAL_MS = 8'000;
constexpr uint32_t RECONNECT_AFTER_MS = 2'000;   /* the agent comes back this long after being dropped */

static float frand(mock_agent_t *a) /* 0..1 */
{
    a->rng = a->rng * 1664525u + 1013904223u;
    return (float)((a->rng >> 8) & 0xFFFF) / 65535.0f;
}

static float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static uint32_t now_of(const mock_agent_t *a)
{
    return a->clock->now_ms(a->clock->ctx);
}

/* One `sys` message with made-up values (the same shapes the old fake telemetry used). */
static size_t make_sys(mock_agent_t *a, char *buf, size_t cap)
{
    float t = (float)now_of(a) / 1000.0f;
    float cpu = clampf(40.0f + 30.0f * sinf(t * 0.35f) + 12.0f * (frand(a) - 0.5f), 1, 100);
    float gpu = clampf(55.0f + 38.0f * sinf(t * 0.21f + 1.0f) + 8.0f * (frand(a) - 0.5f), 1, 100);
    float ram = clampf(14.0f + 4.0f * sinf(t * 0.05f) + 0.6f * (frand(a) - 0.5f), 1, 32);
    a->rx_walk = clampf(a->rx_walk + 6.0f * (frand(a) - 0.5f), 0.1f, 95.0f);
    a->tx_walk = clampf(a->tx_walk + 2.0f * (frand(a) - 0.5f), 0.0f, 20.0f);
    double rx = (double)a->rx_walk * 1e6, tx = (double)a->tx_walk * 1e6;
    float  ping = 12.0f + 8.0f * frand(a);
    float  io_read = clampf(60.0f + 50.0f * sinf(t * 0.4f), 0, 400), io_write = clampf(8.0f + 6.0f * sinf(t * 0.7f), 0, 100);

    int n = 0;

    switch (a->mode) {
    case AGENT_MINIMAL:
        n = snprintf(buf, cap,
                     "{\"t\":\"sys\",\"seq\":%u,\"cpu\":{\"load\":%.1f},\"ram\":{\"used_gb\":%.1f,\"total_gb\":32},"
                     "\"net\":{\"down_bytes_s\":%.0f,\"up_bytes_s\":%.0f},"
                     "\"disks\":[{\"id\":\"C:\",\"used_pct\":62,\"total_gb\":953}]}",
                     a->seq, (double)cpu, (double)ram, rx, tx);
        break;
    case AGENT_BAD:
        n = snprintf(buf, cap,
                     "{\"t\":\"sys\",\"seq\":%u,\"cpu\":{\"load\":%.1f,\"temp\":300},\"gpu\":{\"load\":140,\"temp\":60},"
                     "\"ram\":{\"used_gb\":40,\"total_gb\":32},\"net\":{\"down_bytes_s\":%.0f,\"up_bytes_s\":%.0f},"
                     "\"disks\":[{\"id\":\"C:\",\"used_pct\":62,\"total_gb\":953},{\"id\":\"D:\",\"used_pct\":-5,\"total_gb\":1863}]}",
                     a->seq, (double)cpu, rx, tx);
        break;
    default: {
        char gpu_block[200] = "";
        if (a->mode != AGENT_NO_GPU) {
            float vram = clampf(9.8f + 3.0f * sinf(t * 0.1f), 0.5f, 16);
            snprintf(gpu_block, sizeof gpu_block,
                     "\"gpu\":{\"name\":\"RTX 4080\",\"load\":%.1f,\"temp\":%.1f,\"clock_ghz\":%.2f,"
                     "\"vram_used_gb\":%.1f,\"vram_total_gb\":16},",
                     (double)gpu, (double)(61.0f + 16.0f * sinf(t * 0.21f + 1.2f)), (double)(2.0f + 0.5f * gpu / 100.0f),
                     (double)vram);
        }
        n = snprintf(buf, cap,
                     "{\"t\":\"sys\",\"seq\":%u,\"cpu\":{\"load\":%.1f,\"temp\":%.1f,\"clock_ghz\":%.2f,\"power_w\":%.0f,\"tdp_w\":125},"
                     "%s\"ram\":{\"used_gb\":%.1f,\"total_gb\":32},"
                     "\"net\":{\"name\":\"Ethernet\",\"down_bytes_s\":%.0f,\"up_bytes_s\":%.0f,\"ping_ms\":%.0f},"
                     "\"disks\":[{\"id\":\"C:\",\"used_pct\":62,\"total_gb\":953},{\"id\":\"D:\",\"used_pct\":81,\"total_gb\":1863}],"
                     "\"disk_io\":{\"read_bytes_s\":%.0f,\"write_bytes_s\":%.0f}}",
                     a->seq, (double)cpu, (double)(52.0f + 14.0f * sinf(t * 0.35f + 0.4f)),
                     (double)(3.8f + cpu / 100.0f), (double)(30.0f + cpu * 0.9f), gpu_block, (double)ram, rx, tx,
                     (double)ping, (double)io_read * 1e6, (double)io_write * 1e6);
        break;
    }
    }
    a->seq++;
    return (n > 0 && (size_t)n < cap) ? (size_t)n : 0;
}

static bool agent_connected(void *ctx)
{
    mock_agent_t *a = ctx;
    if (a->mode == AGENT_ABSENT) {
        return false;
    }
    if (!a->connected && (int32_t)(now_of(a) - a->reconnect_ms) >= 0) {   /* the agent finds the device again */
        *a = (mock_agent_t){.io = a->io, .clock = a->clock, .mode = a->mode, .connected = true,
                            .interval_ms = PCLINK_DEFAULT_INTERVAL_MS, .rx_walk = a->rx_walk, .tx_walk = a->tx_walk,
                            .rng = a->rng};
    }
    return a->connected;
}

static size_t agent_recv(void *ctx, char *buf, size_t cap)
{
    mock_agent_t *a = ctx;
    if (!a->connected) {
        return 0;
    }
    if (!a->hello_sent) {
        a->hello_sent = true;
        pclink_hello_t h = {.proto = PCLINK_PROTO};
        snprintf(h.agent, sizeof h.agent, "mock");
        snprintf(h.pc, sizeof h.pc, "SIMULATOR");
        snprintf(h.token, sizeof h.token, "%s", MOCK_AGENT_TOKEN);
        char tmp[256];
        size_t n = pclink_build_hello(tmp, sizeof tmp, &h);
        if (n == 0 || n > cap) {
            return 0;
        }
        memcpy(buf, tmp, n);
        return n;
    }
    if (!a->welcomed || a->mode == AGENT_SILENT) {
        return 0;
    }
    uint32_t interval = a->mode == AGENT_SLOW ? SLOW_INTERVAL_MS : a->interval_ms;
    uint32_t now = now_of(a);
    if (interval == 0 || (int32_t)(now - a->next_ms) < 0) {   /* paused, or not due */
        return 0;
    }
    a->next_ms = now + interval;
    char tmp[PCLINK_MAX_MSG];
    size_t n = make_sys(a, tmp, sizeof tmp);
    if (n == 0 || n > cap) {
        return 0;
    }
    memcpy(buf, tmp, n);
    return n;
}

static bool agent_send(void *ctx, const char *msg, size_t len)
{
    mock_agent_t *a = ctx;
    if (!a->connected) {
        return false;
    }
    switch (pclink_msg_type(msg, len)) {
    case PCLINK_MSG_WELCOME: {
        pclink_welcome_t w;
        if (pclink_parse_welcome(msg, len, &w)) {
            a->interval_ms = w.interval_ms;
            if (!a->welcomed) {
                a->welcomed = true;
                a->next_ms = now_of(a);   /* one sample right after the welcome */
            }
        }
        break;
    }
    case PCLINK_MSG_ERROR:   /* the device refuses us; it closes right after */
        break;
    default:
        break;
    }
    return true;
}

static void agent_close(void *ctx)
{
    mock_agent_t *a = ctx;
    a->connected = false;
    a->reconnect_ms = now_of(a) + RECONNECT_AFTER_MS;
}

void mock_agent_init(mock_agent_t *a, const hal_clock_t *clock, agent_mode_t mode)
{
    *a = (mock_agent_t){.clock = clock, .mode = mode, .connected = mode != AGENT_ABSENT,
                        .interval_ms = PCLINK_DEFAULT_INTERVAL_MS, .rx_walk = 12.0f, .tx_walk = 2.0f, .rng = 12345u};
    a->io = (hal_pclink_t){.ctx = a, .connected = agent_connected, .recv = agent_recv, .send = agent_send,
                           .close = agent_close};
}

const char *mock_agent_mode_label(agent_mode_t mode)
{
    static const char *const LABELS[MOCK_AGENT_MODE_COUNT] = {
        [AGENT_LIVE] = "Live",
        [AGENT_NO_GPU] = "No GPU",
        [AGENT_MINIMAL] = "Minimal (no sensors)",
        [AGENT_BAD] = "Bad values",
        [AGENT_SLOW] = "Slow (8 s)",
        [AGENT_SILENT] = "Silent",
        [AGENT_ABSENT] = "Absent (PC off)",
    };
    return (unsigned)mode < MOCK_AGENT_MODE_COUNT ? LABELS[mode] : "?";
}

void mock_agent_set_mode(mock_agent_t *a, agent_mode_t mode)
{
    a->mode = mode;
    if (mode == AGENT_ABSENT) {
        a->connected = false;
        a->reconnect_ms = now_of(a);   /* ready to come back the moment the mode leaves Absent */
    }
}
