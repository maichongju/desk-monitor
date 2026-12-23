/* The radio of hal.h on the board: the ESP32-C5 behind ESP-Hosted, used through esp_wifi's own calls. Each call to the chip
 * takes some milliseconds and the link needs seconds to come up, so one task does all of it; the HAL's functions only leave
 * a request for it and read what it last found. When to try again is in core/wifi_link.c.
 *
 * Network names and passwords are never logged. The chip is told to keep its settings in RAM only: core/wifi.c is the one
 * place that stores a network. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "driver/gpio.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_hosted.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "board.h"
#include "wifi_link.h"

#define C5_BOOT_GPIO   53       /* high: the C5 starts from its own flash */
#define TICK_MS        200
#define RSSI_MS        3'000
#define SCAN_LIMIT_MS  20'000   /* a full scan of both bands takes about 10 s */
#define SCAN_RECORDS   64
#define STACK          6144

static const char *TAG = "net";

typedef enum { EV_REQUEST, EV_DOWN, EV_ASSOCIATED, EV_ADDRESS, EV_SCANNED } event_kind_t;

typedef struct {
    event_kind_t kind;
    int          reason;
    uint32_t     ip;
} event_t;

/* What the HAL's caller asked for and reads, under `mutex`. */
static struct {
    SemaphoreHandle_t mutex;
    QueueHandle_t     queue;
    hal_wifi_status_t st;
    bool              join, leave;          /* not yet taken by the task */
    char              ssid[HAL_WIFI_SSID_MAX + 1];
    char              pass[HAL_WIFI_PASS_MAX + 1];
    bool              scan_wanted, scanning, scan_ready;
    hal_wifi_ap_t     found[HAL_WIFI_SCAN_MAX];
    size_t            found_count;
} shared;

/* The task's own. */
static wifi_link_t link;
static bool        ready;            /* the chip is up and Wi-Fi started */
static bool        attempting;       /* esp_wifi_connect() is out */
static bool        associated;
static int         own_leaves;       /* disconnects we asked for whose event is still to come */
static uint32_t    scan_started_ms;

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static void lock(void)
{
    xSemaphoreTake(shared.mutex, portMAX_DELAY);
}

static void unlock(void)
{
    xSemaphoreGive(shared.mutex);
}

static void post(event_t ev)
{
    (void)xQueueSend(shared.queue, &ev, 0);
}

/* Runs on the system's event task. */
static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        post((event_t){.kind = EV_ADDRESS, .ip = ((ip_event_got_ip_t *)data)->ip_info.ip.addr});
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        post((event_t){.kind = EV_DOWN, .reason = ((wifi_event_sta_disconnected_t *)data)->reason});
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_CONNECTED) {
        post((event_t){.kind = EV_ASSOCIATED});
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_SCAN_DONE) {
        post((event_t){.kind = EV_SCANNED});
    }
}

static wifi_link_cause_t cause_of(int reason)
{
    switch (reason) {
    case WIFI_REASON_MIC_FAILURE:
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_802_1X_AUTH_FAILED:
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
        return WIFI_LINK_REFUSED;
    case WIFI_REASON_NO_AP_FOUND:
    case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
    case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD:
    case WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD:
        return WIFI_LINK_NOT_FOUND;
    default:
        return WIFI_LINK_LOST;
    }
}

static void publish_state(void)
{
    lock();
    if (!shared.join && !shared.leave) {   /* a request not yet taken up says its own state */
        hal_wifi_state_t was = shared.st.state;
        shared.st.state = link.state;
        if (link.state != HAL_WIFI_CONNECTED) {
            shared.st.ip[0] = '\0';
            shared.st.rssi = 0;
            shared.st.channel = 0;
        }
        if (was != link.state) {
            static const char *const NAMES[] = {"disconnected", "connecting", "connected", "password refused",
                                                "network not found"};
            ESP_LOGI(TAG, "wi-fi: %s", NAMES[link.state]);
        }
    }
    unlock();
}

static void read_signal(void)
{
    wifi_ap_record_t ap;
    if (esp_wifi_sta_get_ap_info(&ap) != ESP_OK) {
        return;
    }
    lock();
    shared.st.rssi = ap.rssi;
    shared.st.channel = ap.primary;
    unlock();
    memset(&ap, 0, sizeof ap);
}

static void drop_connection(void)
{
    if (attempting || associated) {
        if (esp_wifi_disconnect() == ESP_OK) {
            own_leaves++;
        }
        attempting = associated = false;
    }
}

static void attempt(void)
{
    esp_err_t err = esp_wifi_connect();
    attempting = err == ESP_OK;
    if (!attempting) {
        ESP_LOGW(TAG, "wi-fi: the join could not start: %s", esp_err_to_name(err));
        wifi_link_down(&link, WIFI_LINK_LOST, now_ms());
    }
}

/* Takes up a join or a leave that was asked for. */
static void take_requests(void)
{
    static wifi_config_t cfg;   /* holds the password for the length of the call only */
    lock();
    bool join = shared.join, leave = shared.leave;
    memset(&cfg, 0, sizeof cfg);
    if (join) {
        memcpy(cfg.sta.ssid, shared.ssid, strnlen(shared.ssid, sizeof cfg.sta.ssid));
        memcpy(cfg.sta.password, shared.pass, strnlen(shared.pass, sizeof cfg.sta.password));
        memset(shared.pass, 0, sizeof shared.pass);
    }
    shared.join = shared.leave = false;
    bool cut = join && shared.scanning;
    if (cut) {   /* a join ends a running scan with nothing found: scan again once the answer is in */
        shared.scanning = false;
        shared.scan_wanted = true;
    }
    unlock();
    if (cut) {
        (void)esp_wifi_scan_stop();
    }

    if (leave || join) {
        drop_connection();
        wifi_link_leave(&link);
    }
    if (join) {
        cfg.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;   /* the strongest of several access points, and hidden networks */
        cfg.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
        cfg.sta.pmf_cfg.capable = true;
        cfg.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
        esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &cfg);
        memset(&cfg, 0, sizeof cfg);
        wifi_link_join(&link);
        if (err == ESP_OK) {
            attempt();
        } else {
            ESP_LOGW(TAG, "wi-fi: the network could not be set: %s", esp_err_to_name(err));
            wifi_link_down(&link, WIFI_LINK_LOST, now_ms());
        }
    }
}

static int by_signal(const void *a, const void *b)
{
    return ((const wifi_ap_record_t *)b)->rssi - ((const wifi_ap_record_t *)a)->rssi;
}

/* One row per name and band, the strongest first; unnamed networks are left out. */
static void take_scan(bool answered)
{
    static hal_wifi_ap_t out[HAL_WIFI_SCAN_MAX];
    size_t n = 0;
    wifi_ap_record_t *records = heap_caps_calloc(SCAN_RECORDS, sizeof *records, MALLOC_CAP_SPIRAM);
    uint16_t count = SCAN_RECORDS;
    if (answered && records != nullptr && esp_wifi_scan_get_ap_records(&count, records) == ESP_OK) {
        qsort(records, count, sizeof *records, by_signal);
        for (uint16_t i = 0; i < count && n < HAL_WIFI_SCAN_MAX; i++) {
            const wifi_ap_record_t *r = &records[i];
            char name[HAL_WIFI_SSID_MAX + 1] = {};
            memcpy(name, r->ssid, strnlen((const char *)r->ssid, HAL_WIFI_SSID_MAX));
            bool known = name[0] == '\0';
            for (size_t j = 0; !known && j < n; j++) {
                known = strcmp(out[j].ssid, name) == 0 && (out[j].channel >= 32) == (r->primary >= 32);
            }
            if (!known) {
                out[n] = (hal_wifi_ap_t){.rssi = r->rssi, .channel = r->primary, .secured = r->authmode != WIFI_AUTH_OPEN &&
                                                                                          r->authmode != WIFI_AUTH_OWE};
                memcpy(out[n].ssid, name, sizeof name);
                n++;
            }
        }
    } else {
        (void)esp_wifi_clear_ap_list();
    }
    free(records);
    int strongest = n > 0 ? out[0].rssi : 0, high = 0;
    for (size_t i = 0; i < n; i++) {
        high += out[i].channel >= 32;
    }
    ESP_LOGI(TAG, "wi-fi: scan found %u networks, %d on 5 GHz, strongest %d dBm", (unsigned)n, high, strongest);
    lock();
    memcpy(shared.found, out, n * sizeof out[0]);
    shared.found_count = n;
    shared.scanning = false;
    shared.scan_ready = true;
    unlock();
}

static void start_scan(void)
{
    lock();
    bool wanted = shared.scan_wanted;
    unlock();
    if (!wanted || attempting) {   /* a scan would cut a join short: it waits for the answer */
        return;
    }
    const wifi_scan_config_t cfg = {.scan_type = WIFI_SCAN_TYPE_ACTIVE};
    esp_err_t err = esp_wifi_scan_start(&cfg, false);
    lock();
    shared.scan_wanted = false;
    shared.scanning = err == ESP_OK;
    unlock();
    scan_started_ms = now_ms();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "wi-fi: scan failed to start: %s", esp_err_to_name(err));
        take_scan(false);
    }
}

static void handle(const event_t *ev)
{
    switch (ev->kind) {
    case EV_REQUEST:
        break;
    case EV_ASSOCIATED:
        attempting = false;   /* only the address is missing: if none comes, a scan must still be possible */
        associated = true;
        break;
    case EV_ADDRESS:
        attempting = false;
        associated = true;
        own_leaves = 0;   /* their events came before this one; a count left over would hide a real loss */
        wifi_link_up(&link);
        if (link.state == HAL_WIFI_CONNECTED) {
            const uint8_t *b = (const uint8_t *)&ev->ip;   /* in network order; never logged */
            lock();
            snprintf(shared.st.ip, sizeof shared.st.ip, "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
            unlock();
            read_signal();
        }
        break;
    case EV_DOWN:
        if (own_leaves > 0 && ev->reason == WIFI_REASON_ASSOC_LEAVE) {
            own_leaves--;
            break;
        }
        attempting = associated = false;
        ESP_LOGI(TAG, "wi-fi: lost or not joined, reason %d", ev->reason);
        wifi_link_down(&link, cause_of(ev->reason), now_ms());
        break;
    case EV_SCANNED: {
        lock();
        bool expected = shared.scanning;
        unlock();
        if (expected) {
            take_scan(true);
        } else {
            (void)esp_wifi_clear_ap_list();   /* the end of a scan that was cut short */
        }
        break;
    }
    }
}

static bool start_radio(void)
{
    const gpio_config_t boot = {.pin_bit_mask = 1ULL << C5_BOOT_GPIO, .mode = GPIO_MODE_OUTPUT};
    gpio_set_level(C5_BOOT_GPIO, 1);
    esp_err_t err = gpio_config(&boot);
    gpio_set_level(C5_BOOT_GPIO, 1);
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    const char *step = "link";
    if (err == ESP_OK) {
        err = (esp_err_t)esp_hosted_connect_to_slave();
    }
    if (err == ESP_OK) {
        err = esp_event_loop_create_default();
        err = err == ESP_ERR_INVALID_STATE ? ESP_OK : err;   /* already there */
    }
    if (err == ESP_OK && esp_netif_create_default_wifi_sta() == nullptr) {
        err = ESP_FAIL;
    }
    if (err == ESP_OK) {
        step = "start";
        err = esp_wifi_init(&cfg);
    }
    if (err == ESP_OK) {
        step = "settings in RAM";
        err = esp_wifi_set_storage(WIFI_STORAGE_RAM);
    }
    if (err == ESP_OK) {
        step = "start";
        err = esp_wifi_set_mode(WIFI_MODE_STA);
    }
    if (err == ESP_OK) {
        (void)esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, nullptr, nullptr);
        (void)esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, nullptr, nullptr);
        err = esp_wifi_start();
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "wi-fi: the radio did not start (%s: %s)", step, esp_err_to_name(err));
        return false;
    }
    ESP_LOGI(TAG, "wi-fi: the radio is up after %lu ms", (unsigned long)now_ms());
    return true;
}

static void task(void *arg)
{
    (void)arg;
    ready = start_radio();
    if (!ready) {   /* nothing to drive: requests are refused from here on */
        lock();
        shared.st = (hal_wifi_status_t){.state = HAL_WIFI_DISCONNECTED};
        unlock();
    }
    uint32_t next_signal = 0;
    while (true) {
        event_t ev;
        bool got = xQueueReceive(shared.queue, &ev, pdMS_TO_TICKS(TICK_MS)) == pdTRUE;
        if (!ready) {
            lock();
            if (shared.join) {
                shared.st = (hal_wifi_status_t){.state = HAL_WIFI_DISCONNECTED};
                shared.join = false;
                memset(shared.pass, 0, sizeof shared.pass);
            }
            unlock();
            continue;
        }
        take_requests();   /* before the events: what was asked for last wins */
        if (got) {
            handle(&ev);
        }
        lock();
        bool scanning = shared.scanning;
        unlock();
        if (scanning && now_ms() - scan_started_ms > SCAN_LIMIT_MS) {
            (void)esp_wifi_scan_stop();
            take_scan(false);
            scanning = false;
        }
        if (!scanning) {
            start_scan();
            if (wifi_link_due(&link, now_ms())) {
                attempt();
            }
        }
        if (associated && link.state == HAL_WIFI_CONNECTED && (int32_t)(now_ms() - next_signal) >= 0) {
            next_signal = now_ms() + RSSI_MS;
            read_signal();
        }
        publish_state();
    }
}

/* ---- hal_wifi_t ---- */

static bool scan_start(void *ctx)
{
    (void)ctx;
    lock();
    bool free_now = !shared.scan_wanted && !shared.scanning;
    if (free_now) {
        shared.scan_wanted = true;
        shared.scan_ready = false;
    }
    unlock();
    if (free_now) {
        post((event_t){.kind = EV_REQUEST});
    }
    return free_now;
}

static bool scan_take(void *ctx, hal_wifi_ap_t *out, size_t max, size_t *count)
{
    (void)ctx;
    lock();
    bool have = shared.scan_ready;
    if (have) {
        size_t n = shared.found_count < max ? shared.found_count : max;
        memcpy(out, shared.found, n * sizeof out[0]);
        *count = n;
        shared.scan_ready = false;
    }
    unlock();
    return have;
}

static bool join(void *ctx, const char *ssid, const char *password)
{
    (void)ctx;
    if (ssid == nullptr || ssid[0] == '\0' || strlen(ssid) > HAL_WIFI_SSID_MAX ||
        (password != nullptr && strlen(password) > HAL_WIFI_PASS_MAX)) {
        return false;
    }
    lock();
    shared.st = (hal_wifi_status_t){.state = HAL_WIFI_CONNECTING};
    snprintf(shared.st.ssid, sizeof shared.st.ssid, "%s", ssid);
    snprintf(shared.ssid, sizeof shared.ssid, "%s", ssid);
    memset(shared.pass, 0, sizeof shared.pass);
    snprintf(shared.pass, sizeof shared.pass, "%s", password != nullptr ? password : "");
    shared.join = true;
    shared.leave = false;
    unlock();
    post((event_t){.kind = EV_REQUEST});
    return true;
}

static void leave(void *ctx)
{
    (void)ctx;
    lock();
    shared.st = (hal_wifi_status_t){.state = HAL_WIFI_DISCONNECTED};
    shared.join = false;
    shared.leave = true;
    memset(shared.pass, 0, sizeof shared.pass);
    unlock();
    post((event_t){.kind = EV_REQUEST});
}

static void status(void *ctx, hal_wifi_status_t *out)
{
    (void)ctx;
    lock();
    *out = shared.st;
    unlock();
}

const hal_wifi_t *board_wifi(void)
{
    static const hal_wifi_t WIFI = {.scan_start = scan_start, .scan_take = scan_take, .connect = join, .disconnect = leave,
                                    .status = status};
    static bool started;
    if (!started) {
        /* The components' own lines would name the network and give the address. */
        esp_log_level_set("rpc_utils", ESP_LOG_ERROR);
        esp_log_level_set("esp_netif_handlers", ESP_LOG_WARN);
        /* Here and not on the task: whatever asks the network before the radio is up then gets an ordinary failure. */
        ESP_ERROR_CHECK(esp_netif_init());
        /* The web server and mDNS start at once and want the event loop. */
        ESP_ERROR_CHECK(esp_event_loop_create_default());
        shared.mutex = xSemaphoreCreateMutex();
        shared.queue = xQueueCreate(16, sizeof(event_t));
        assert(shared.mutex != nullptr && shared.queue != nullptr);
        BaseType_t made = xTaskCreateWithCaps(task, "wifi", STACK, nullptr, 4, nullptr, MALLOC_CAP_SPIRAM);
        assert(made == pdPASS);
        started = true;
    }
    return &WIFI;
}

/* For the measuring build: the station is switched off and on again, as if the network had gone and come back. */
void board_wifi_off(bool off)
{
    if (off) {
        (void)esp_wifi_stop();
    } else {
        (void)esp_wifi_start();
    }
}
