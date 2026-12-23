#include "card.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

#include "diskio_impl.h"
#include "diskio_sdmmc.h"
#include "driver/sdmmc_host.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "ff.h"
#include "sd_pwr_ctrl_by_on_chip_ldo.h"
#include "sdmmc_cmd.h"

static const char *TAG = "card";

#define CARD_LDO 4

static sdmmc_card_t *card;

/* The radio has started the controller already, and must not lose it when a card cannot be read. */
static esp_err_t keep_host(void)
{
    return ESP_OK;
}

/* A look for a card that is not there logs several errors in the drivers; after the first time they say nothing new. */
static void quiet(bool on)
{
    static const char *const TAGS[] = {"vfs_fat_sdmmc", "sdmmc_common", "sdmmc_cmd", "sdmmc_sd", "sdmmc_io",
                                       "sdmmc_periph", "sdmmc_req", "SD_HOST", "sd_pwr_ctrl", "gpio", "diskio_sdmmc"};
    for (size_t i = 0; i < sizeof TAGS / sizeof TAGS[0]; i++) {
        esp_log_level_set(TAGS[i], on ? ESP_LOG_NONE : ESP_LOG_INFO);
    }
}

bool card_start(void)
{
    static sd_pwr_ctrl_handle_t power;
    static bool failed;
    if (card != nullptr) {
        return true;
    }
    if (power == nullptr &&
        sd_pwr_ctrl_new_on_chip_ldo(&(sd_pwr_ctrl_ldo_config_t){.ldo_chan_id = CARD_LDO}, &power) != ESP_OK) {
        return false;
    }
    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.slot = SDMMC_HOST_SLOT_0;
    host.max_freq_khz = SDMMC_FREQ_HIGHSPEED;
    host.pwr_ctrl_handle = power;
    host.init = keep_host;
    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
    slot.width = 4;
    slot.clk = 43;
    slot.cmd = 44;
    slot.d0 = 39;
    slot.d1 = 40;
    slot.d2 = 41;
    slot.d3 = 42;
    slot.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;
    esp_vfs_fat_sdmmc_mount_config_t mount = {.format_if_mount_failed = false, .max_files = 3};
    if (failed) {
        quiet(true);
    }
    esp_err_t err = esp_vfs_fat_sdmmc_mount(CARD_ROOT, &host, &slot, &mount, &card);
    if (failed) {
        quiet(false);
    }
    if (err != ESP_OK) {
        card = nullptr;
        if (!failed) {
            ESP_LOGI(TAG, "no card: %s", esp_err_to_name(err));
        }
        failed = true;
        return false;
    }
    failed = false;
    ESP_LOGI(TAG, "%llu MB, %d kHz", (unsigned long long)card->csd.capacity * card->csd.sector_size / (1024 * 1024),
             card->real_freq_khz);
    return true;
}

void card_stop(void)
{
    if (card != nullptr) {
        (void)esp_vfs_fat_sdcard_unmount(CARD_ROOT, card);
        card = nullptr;
    }
}

static bool fs_open(void *ctx)
{
    (void)ctx;
    if (!card_start()) {
        return false;
    }
    if (mkdir(CARD_LOG_DIR, 0775) != 0 && errno != EEXIST) {
        card_stop();
        return false;
    }
    return true;
}

static void fs_close(void *ctx)
{
    (void)ctx;
    card_stop();
}

/* FatFs itself, because its directory entries carry the sizes. */
static bool fs_list(void *ctx, hal_logfs_each_t each, void *user)
{
    (void)ctx;
    if (card == nullptr) {
        return false;
    }
    char path[16];
    snprintf(path, sizeof path, "%u:/dashlog", (unsigned)ff_diskio_get_pdrv_card(card));
    FF_DIR dir;
    if (f_opendir(&dir, path) != FR_OK) {
        return false;
    }
    FILINFO info;
    FRESULT res;
    while ((res = f_readdir(&dir, &info)) == FR_OK && info.fname[0] != '\0') {
        if ((info.fattrib & AM_DIR) == 0) {
            each(user, info.fname, info.fsize);
        }
    }
    (void)f_closedir(&dir);
    return res == FR_OK;
}

static void path_of(char *to, size_t cap, const char *name)
{
    snprintf(to, cap, "%s/%s", CARD_LOG_DIR, name);
}

static bool fs_append(void *ctx, const char *name, const void *data, size_t len)
{
    (void)ctx;
    char path[64];
    path_of(path, sizeof path, name);
    int fd = open(path, O_WRONLY | O_APPEND | O_CREAT, 0664);
    if (fd < 0) {
        return false;
    }
    bool ok = write(fd, data, len) == (ssize_t)len && fsync(fd) == 0;
    return close(fd) == 0 && ok;
}

static bool fs_remove(void *ctx, const char *name)
{
    (void)ctx;
    char path[64];
    path_of(path, sizeof path, name);
    return unlink(path) == 0;
}

static bool fs_rename(void *ctx, const char *from, const char *to)
{
    (void)ctx;
    char a[64], b[64];
    path_of(a, sizeof a, from);
    path_of(b, sizeof b, to);
    return rename(a, b) == 0;
}

static bool fs_space(void *ctx, uint64_t *total, uint64_t *free_bytes)
{
    (void)ctx;
    return esp_vfs_fat_info(CARD_ROOT, total, free_bytes) == ESP_OK;
}

const hal_logfs_t *card_logfs(void)
{
    static const hal_logfs_t FS = {.open = fs_open, .close = fs_close, .list = fs_list, .append = fs_append,
                                   .remove = fs_remove, .rename = fs_rename, .space = fs_space};
    return &FS;
}
