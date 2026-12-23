/* Network time (board.h). ESP-IDF's SNTP client would set the chip's clock by itself; sntp_sync_time() below takes its
 * place, because that clock may hold a time the user set by hand. The answer is kept as an offset from the chip's
 * timer instead. It asks at start and then every CONFIG_LWIP_SNTP_UPDATE_DELAY (a day). */
#include <sys/time.h>

#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "esp_sntp.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"

#include "board.h"

static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
static int64_t      offset_ms;   /* network time minus the timer */
static bool         known, fresh;

void sntp_sync_time(struct timeval *tv)
{
    int64_t offset = (int64_t)tv->tv_sec * 1000 + tv->tv_usec / 1000 - esp_timer_get_time() / 1000;
    taskENTER_CRITICAL(&mux);
    offset_ms = offset;
    known = fresh = true;
    taskEXIT_CRITICAL(&mux);
    sntp_set_sync_status(SNTP_SYNC_STATUS_COMPLETED);
    ESP_LOGI("time", "network time received");
}

void board_sntp_start(void)
{
    const esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    ESP_ERROR_CHECK(esp_netif_sntp_init(&cfg));
}

bool board_sntp_take(void)
{
    taskENTER_CRITICAL(&mux);
    bool was = fresh;
    fresh = false;
    taskEXIT_CRITICAL(&mux);
    return was;
}

bool board_net_unix_ms(int64_t *unix_ms)
{
    taskENTER_CRITICAL(&mux);
    bool    have = known;
    int64_t offset = offset_ms;
    taskEXIT_CRITICAL(&mux);
    if (have) {
        *unix_ms = offset + esp_timer_get_time() / 1000;
    }
    return have;
}
