/* The settings store (hal_kv_t) on NVS. NVS writes each value as it is set and skips one that has not changed, so
 * "commit" only has to say whether that all went well; a power cut leaves every key with its old or its new value.
 * NVS may be used from several tasks. Nothing stored is ever logged, only key names and error codes. */
#include <string.h>

#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"

#include "board.h"

#define NAMESPACE "dash"

static const char  *TAG = "kv";
static nvs_handle_t handle;
static bool         opened;

static void failed(const char *what, const char *key, esp_err_t err)
{
    ESP_LOGE(TAG, "%s %s: %s", what, key, esp_err_to_name(err));
}

static bool get_i32(void *ctx, const char *key, int32_t *out)
{
    (void)ctx;
    return opened && nvs_get_i32(handle, key, out) == ESP_OK;   /* not stored, or holds text */
}

static bool set_i32(void *ctx, const char *key, int32_t value)
{
    (void)ctx;
    if (!opened) {
        return false;
    }
    esp_err_t err = nvs_set_i32(handle, key, value);
    if (err != ESP_OK) {
        failed("write", key, err);
    }
    return err == ESP_OK;
}

static bool get_str(void *ctx, const char *key, char *out, size_t cap)
{
    (void)ctx;
    char   whole[HAL_KV_STR_MAX];
    size_t len = sizeof whole;
    if (!opened || cap == 0 || nvs_get_str(handle, key, whole, &len) != ESP_OK) {
        return false;
    }
    size_t n = strlen(whole);
    n = n < cap - 1 ? n : cap - 1;
    memcpy(out, whole, n);
    out[n] = '\0';
    return true;
}

static bool set_str(void *ctx, const char *key, const char *value)
{
    (void)ctx;
    if (!opened || value == nullptr || strlen(value) >= HAL_KV_STR_MAX || strpbrk(value, "\r\n") != nullptr) {
        return false;
    }
    esp_err_t err = nvs_set_str(handle, key, value);
    if (err != ESP_OK) {
        failed("write", key, err);
    }
    return err == ESP_OK;
}

static bool commit(void *ctx)
{
    (void)ctx;
    if (!opened) {
        return false;
    }
    esp_err_t err = nvs_commit(handle);
    if (err != ESP_OK) {
        failed("commit", NAMESPACE, err);
    }
    return err == ESP_OK;
}

hal_kv_t *board_kv(void)
{
    static hal_kv_t KV = {.get_i32 = get_i32, .set_i32 = set_i32, .get_str = get_str, .set_str = set_str, .commit = commit};
    static bool tried;
    if (tried) {
        return &KV;
    }
    tried = true;
    esp_err_t err = nvs_flash_init();
    /* The one case ESP-IDF says to start over: the partition has no free page or was written by a newer NVS. */
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "%s: erasing the settings partition", esp_err_to_name(err));
        err = nvs_flash_erase();
        err = err == ESP_OK ? nvs_flash_init() : err;
    }
    if (err == ESP_OK) {
        err = nvs_open(NAMESPACE, NVS_READWRITE, &handle);
    }
    opened = err == ESP_OK;
    if (opened) {
        nvs_stats_t stats;
        if (nvs_get_stats(nullptr, &stats) == ESP_OK) {
            ESP_LOGI(TAG, "settings store: %u of %u entries used", (unsigned)stats.used_entries, (unsigned)stats.total_entries);
        }
    } else {
        ESP_LOGE(TAG, "settings store cannot be opened (%s): defaults, and nothing is saved", esp_err_to_name(err));
    }
    return &KV;
}

void board_kv_usage(unsigned *used, unsigned *total)
{
    nvs_stats_t stats = {};
    (void)nvs_get_stats(nullptr, &stats);
    *used = (unsigned)stats.used_entries;
    *total = (unsigned)stats.total_entries;
}
