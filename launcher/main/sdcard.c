#include "sdcard.h"
#include "driver/sdmmc_host.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "sdmmc_cmd.h"
#include "shelf.h"

// Pins as in Waveshare's V2_14_LVGL_SD_Test: one data line, no switch that tells whether a card is in.
enum { PIN_CLK = 2, PIN_CMD = 1, PIN_D0 = 3 };
static const char *TAG = "sd";
static SemaphoreHandle_t use;
static volatile int changes;
static sdmmc_card_t *card;
static volatile int state = CARD_NONE, khz = SDMMC_FREQ_HIGHSPEED;

void sd_start(void) { use = xSemaphoreCreateMutex(); }
bool sd_keep(int ms) { return xSemaphoreTake(use, pdMS_TO_TICKS(ms)) == pdTRUE; }
void sd_let_go(void) { xSemaphoreGive(use); }
int sd_changes(void) { return changes; }
static void drop(void)
{
    if (card) esp_vfs_fat_sdcard_unmount(SD_PATH, card);
    card = 0;
    state = CARD_NONE;
    changes++;
}
static void mount(void)
{
    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.max_freq_khz = khz;
    host.flags = SDMMC_HOST_FLAG_1BIT | SDMMC_HOST_FLAG_DEINIT_ARG; // the second belongs to how the default shuts the slot down
    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
    slot.width = 1; slot.clk = PIN_CLK; slot.cmd = PIN_CMD; slot.d0 = PIN_D0;
    slot.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;
    const esp_vfs_fat_mount_config_t how = { .format_if_mount_failed = false, .max_files = 4 };
    esp_err_t e = esp_vfs_fat_sdmmc_mount(SD_PATH, &host, &slot, &how, &card);
    state = e == ESP_OK ? CARD_READY : e == ESP_FAIL ? CARD_UNREADABLE : CARD_NONE; // ESP_FAIL: a card without a file system it knows
    if (e != ESP_OK) { card = 0; return; }
    changes++;
    ESP_LOGI(TAG, "%d MB at %d kHz", sd_size_mb(), card->real_freq_khz);
}
static bool check(void)
{
    int before = state;
    static bool quiet;
    if (!quiet) { quiet = true; esp_log_level_set("sdmmc_common", ESP_LOG_NONE); esp_log_level_set("vfs_fat_sdmmc", ESP_LOG_NONE); esp_log_level_set("sdmmc_sd", ESP_LOG_NONE); esp_log_level_set("sdmmc_req", ESP_LOG_NONE); esp_log_level_set("sdmmc_periph", ESP_LOG_NONE); }
    if (card && sdmmc_get_status(card) != ESP_OK && sdmmc_get_status(card) != ESP_OK) { drop(); return true; }
    if (!card) mount();
    return state != before;
}
bool sd_check(void)
{
    if (!sd_keep(0)) return false; // it is in use, so it is there
    const bool news = check();
    sd_let_go();
    return news;
}
int sd_state(void) { return state; }
int sd_size_mb(void) { return card ? (int)((uint64_t)card->csd.capacity * card->csd.sector_size / 1000000) : 0; }
void sd_forget(void)
{
    if (!sd_keep(0)) return;
    if (card) drop();
    sd_let_go();
}
void sd_slower(void)
{
    if (!card || khz == SDMMC_FREQ_DEFAULT || !sd_keep(0)) return;
    khz = SDMMC_FREQ_DEFAULT;
    ESP_LOGW(TAG, "going down to %d kHz", khz);
    drop();
    mount();
    sd_let_go();
}
