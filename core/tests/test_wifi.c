#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "hal_sim.h"
#include "wifi.h"
#include "wifi_sim.h"

static uint32_t t_ms;

static uint32_t fake_now(void *ctx)
{
    (void)ctx;
    return t_ms;
}

static const hal_clock_t CLOCK = {.now_ms = fake_now};

static void advance(wifi_t *w, uint32_t ms)
{
    t_ms += ms;
    wifi_poll(w);
}

static void test_bars_and_band(void)
{
    assert(wifi_bars(-40) == 4 && wifi_bars(-55) == 4);
    assert(wifi_bars(-60) == 3 && wifi_bars(-70) == 2 && wifi_bars(-90) == 1);
    assert(strcmp(wifi_band(6), "2.4 GHz") == 0);
    assert(strcmp(wifi_band(36), "5 GHz") == 0);
}

static void test_scan_sorts_strongest_first(void)
{
    hal_sim_kv_t kv;
    hal_sim_kv_open(&kv, nullptr);
    wifi_t w;
    wifi_init(&w, hal_sim_wifi(&CLOCK, false), &kv.kv);

    assert(w.count == 0 && !w.scanned);
    assert(wifi_scan(&w) && w.scanning);
    assert(!wifi_scan(&w));   /* one at a time */
    advance(&w, HAL_SIM_WIFI_SCAN_MS - 1);
    assert(w.scanning && w.count == 0);
    uint32_t before = wifi_revision(&w);
    advance(&w, 1);
    assert(!w.scanning && w.scanned && w.count == 6);
    assert(wifi_revision(&w) != before);
    for (size_t i = 1; i < w.count; i++) {
        assert(w.nearby[i - 1].rssi >= w.nearby[i].rssi);
    }
    assert(strcmp(w.nearby[0].ssid, "Home-WiFi") == 0);
}

static void test_join_saves_only_on_success(void)
{
    hal_sim_kv_t kv;
    hal_sim_kv_open(&kv, nullptr);
    wifi_t w;
    wifi_init(&w, hal_sim_wifi(&CLOCK, false), &kv.kv);
    char buf[HAL_KV_STR_MAX];

    assert(w.st.state == HAL_WIFI_DISCONNECTED);
    assert(wifi_join(&w, "Office-5G", "short"));
    wifi_poll(&w);
    assert(w.st.state == HAL_WIFI_CONNECTING);
    advance(&w, HAL_SIM_WIFI_JOIN_MS);
    assert(w.st.state == HAL_WIFI_FAILED_AUTH);
    assert(!kv.kv.get_str(kv.kv.ctx, WIFI_KEY_SSID, buf, sizeof buf));   /* a wrong password is not kept */
    assert(w.pending_ssid[0] == '\0' && w.pending_pass[0] == '\0');

    assert(wifi_join(&w, "Office-5G", "longenough"));
    advance(&w, HAL_SIM_WIFI_JOIN_MS);
    assert(w.st.state == HAL_WIFI_CONNECTED);
    assert(strcmp(w.st.ip, "192.168.1.42") == 0 && w.st.channel == 44);
    assert(kv.kv.get_str(kv.kv.ctx, WIFI_KEY_SSID, buf, sizeof buf) && strcmp(buf, "Office-5G") == 0);
    assert(kv.kv.get_str(kv.kv.ctx, WIFI_KEY_PASS, buf, sizeof buf) && strcmp(buf, "longenough") == 0);
    assert(w.pending_pass[0] == '\0');   /* the copy in memory is wiped once saved */
    assert(wifi_is_saved(&w, "Office-5G") && !wifi_is_saved(&w, "Home-WiFi"));
}

static void test_open_hidden_and_unknown(void)
{
    hal_sim_kv_t kv;
    hal_sim_kv_open(&kv, nullptr);
    wifi_t w;
    wifi_init(&w, hal_sim_wifi(&CLOCK, false), &kv.kv);

    assert(wifi_join(&w, "CoffeeShop Guest", nullptr));   /* open: no password */
    advance(&w, HAL_SIM_WIFI_JOIN_MS);
    assert(w.st.state == HAL_WIFI_CONNECTED);

    assert(wifi_join(&w, "MyHiddenNet", "hiddenpass"));
    advance(&w, HAL_SIM_WIFI_JOIN_MS);
    assert(w.st.state == HAL_WIFI_CONNECTED && strcmp(w.st.ssid, "MyHiddenNet") == 0);

    assert(wifi_join(&w, "NoSuchNet", "whatever1"));
    advance(&w, HAL_SIM_WIFI_JOIN_MS);
    assert(w.st.state == HAL_WIFI_FAILED_NOT_FOUND);

    assert(!wifi_join(&w, "", "x"));
    char too_long[HAL_WIFI_SSID_MAX + 2];
    memset(too_long, 'a', sizeof too_long - 1);
    too_long[sizeof too_long - 1] = '\0';
    assert(!wifi_join(&w, too_long, nullptr));
}

static void test_restore_and_forget(void)
{
    hal_sim_kv_t kv;
    hal_sim_kv_open(&kv, nullptr);
    (void)kv.kv.set_str(kv.kv.ctx, WIFI_KEY_SSID, "Office-5G");
    (void)kv.kv.set_str(kv.kv.ctx, WIFI_KEY_PASS, "longenough");
    wifi_t w;
    wifi_init(&w, hal_sim_wifi(&CLOCK, false), &kv.kv);

    assert(wifi_restore(&w));
    advance(&w, HAL_SIM_WIFI_JOIN_MS);
    assert(w.st.state == HAL_WIFI_CONNECTED && strcmp(w.st.ssid, "Office-5G") == 0);
    assert(!wifi_restore(&w));   /* already up */
    assert(!wifi_join_saved(&w, "Home-WiFi"));

    wifi_forget(&w);
    assert(w.st.state == HAL_WIFI_DISCONNECTED);
    assert(!wifi_is_saved(&w, "Office-5G"));
    assert(!wifi_restore(&w));   /* nothing saved */
}

static void test_disconnect_keeps_saved(void)
{
    hal_sim_kv_t kv;
    hal_sim_kv_open(&kv, nullptr);
    wifi_t w;
    wifi_init(&w, hal_sim_wifi(&CLOCK, true), &kv.kv);
    assert(w.st.state == HAL_WIFI_CONNECTED && strcmp(w.st.ssid, "Home-WiFi") == 0);

    assert(wifi_join(&w, "Office-5G", "longenough"));
    advance(&w, HAL_SIM_WIFI_JOIN_MS);
    wifi_disconnect(&w);
    assert(w.st.state == HAL_WIFI_DISCONNECTED);
    assert(wifi_is_saved(&w, "Office-5G"));   /* disconnecting is not forgetting */
    assert(wifi_join_saved(&w, "Office-5G"));
    advance(&w, HAL_SIM_WIFI_JOIN_MS);
    assert(w.st.state == HAL_WIFI_CONNECTED);
}

int main(void)
{
    test_bars_and_band();
    test_scan_sorts_strongest_first();
    test_join_saves_only_on_success();
    test_open_hidden_and_unknown();
    test_restore_and_forget();
    test_disconnect_keeps_saved();
    puts("test_wifi: ok");
    return 0;
}
