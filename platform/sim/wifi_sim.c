#include "wifi_sim.h"

#include <stdio.h>
#include <string.h>

static const hal_wifi_ap_t NETWORKS[] = {
    {"Home-WiFi", -48, 36, true},
    {"Office-5G", -52, 44, true},
    {"Neighbors_2G", -63, 6, true},
    {"CoffeeShop Guest", -71, 11, false},
    {"TP-Link_4F2A", -74, 1, true},
    {"Long-network-name-that-is-cut", -86, 9, true},
};
#define NETWORK_COUNT (sizeof NETWORKS / sizeof NETWORKS[0])

static const char HIDDEN[] = "MyHiddenNet";
static const char WRONG[] = "wrongpass";

static struct {
    const hal_clock_t *clock;
    hal_wifi_status_t  st;
    bool               scanning, scan_ready;
    uint32_t           scan_at, join_at;
    hal_wifi_ap_t      join_ap;    /* the network being joined */
    bool               join_ok;    /* the join will succeed */
    bool               empty;      /* a scan finds nothing */
} sim;

static uint32_t now(void)
{
    return sim.clock->now_ms(sim.clock->ctx);
}

static const hal_wifi_ap_t *find(const char *ssid)
{
    for (size_t i = 0; i < NETWORK_COUNT; i++) {
        if (strcmp(NETWORKS[i].ssid, ssid) == 0) {
            return &NETWORKS[i];
        }
    }
    return nullptr;
}

static void settle(void)
{
    if (sim.st.state == HAL_WIFI_CONNECTING && (int32_t)(now() - sim.join_at) >= 0) {
        if (sim.join_ok) {
            sim.st.state = HAL_WIFI_CONNECTED;
            sim.st.rssi = sim.join_ap.rssi;
            sim.st.channel = sim.join_ap.channel;
            snprintf(sim.st.ip, sizeof sim.st.ip, "192.168.1.42");
        } else {
            sim.st.state = find(sim.st.ssid) || strcmp(sim.st.ssid, HIDDEN) == 0 ? HAL_WIFI_FAILED_AUTH
                                                                                 : HAL_WIFI_FAILED_NOT_FOUND;
        }
    }
    if (sim.scanning && (int32_t)(now() - sim.scan_at) >= 0) {
        sim.scanning = false;
        sim.scan_ready = true;
    }
}

static bool scan_start(void *ctx)
{
    (void)ctx;
    settle();
    if (sim.scanning) {
        return false;
    }
    sim.scanning = true;
    sim.scan_ready = false;
    sim.scan_at = now() + HAL_SIM_WIFI_SCAN_MS;
    return true;
}

static bool scan_take(void *ctx, hal_wifi_ap_t *out, size_t max, size_t *count)
{
    (void)ctx;
    settle();
    if (!sim.scan_ready) {
        return false;
    }
    sim.scan_ready = false;
    size_t n = sim.empty ? 0 : NETWORK_COUNT < max ? NETWORK_COUNT : max;
    memcpy(out, NETWORKS, n * sizeof out[0]);
    *count = n;
    return true;
}

static bool connect(void *ctx, const char *ssid, const char *password)
{
    (void)ctx;
    if (ssid == nullptr || ssid[0] == '\0' || strlen(ssid) > HAL_WIFI_SSID_MAX ||
        (password != nullptr && strlen(password) > HAL_WIFI_PASS_MAX)) {
        return false;
    }
    size_t plen = password != nullptr ? strlen(password) : 0;
    const hal_wifi_ap_t *known = find(ssid);
    sim.st = (hal_wifi_status_t){.state = HAL_WIFI_CONNECTING};
    snprintf(sim.st.ssid, sizeof sim.st.ssid, "%s", ssid);
    sim.join_at = now() + HAL_SIM_WIFI_JOIN_MS;
    if (known != nullptr) {
        sim.join_ap = *known;
        sim.join_ok = known->secured ? plen >= 8 && strcmp(password, WRONG) != 0 : true;
    } else if (strcmp(ssid, HIDDEN) == 0) {
        sim.join_ap = (hal_wifi_ap_t){.rssi = -60, .channel = 40, .secured = true};
        sim.join_ok = plen == 0 || plen >= 8;
    } else {
        sim.join_ok = false;
    }
    return true;
}

static void disconnect(void *ctx)
{
    (void)ctx;
    sim.st = (hal_wifi_status_t){.state = HAL_WIFI_DISCONNECTED};
}

static void status(void *ctx, hal_wifi_status_t *out)
{
    (void)ctx;
    settle();
    *out = sim.st;
}

void hal_sim_wifi_empty(void)
{
    sim.empty = true;
}

const hal_wifi_t *hal_sim_wifi(const hal_clock_t *clock, bool connected)
{
    static const hal_wifi_t wifi = {.scan_start = scan_start, .scan_take = scan_take, .connect = connect,
                                    .disconnect = disconnect, .status = status};
    sim.clock = clock;
    sim.scanning = sim.scan_ready = false;
    sim.st = (hal_wifi_status_t){.state = HAL_WIFI_DISCONNECTED};
    if (connected) {
        (void)connect(nullptr, "Home-WiFi", "password");
        sim.join_at = now();
        settle();
    }
    return &wifi;
}
