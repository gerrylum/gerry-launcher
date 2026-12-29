#include "updater.h"
#include <stdlib.h>
#include <string.h>
#include "esp_app_desc.h"
#include "esp_app_format.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "mbedtls/sha256.h"

// The network task has its stack in slow memory, which can't be reached while the flash memory is written.
// So a helper with a stack in fast memory does that part. It only exists during an update.
#define BLOCK 0x10000
enum { DO_ERASE, DO_WRITE, DO_FINISH, DO_END };
static const char *TAG = "updater";
static struct { int what; const void *data; size_t n; const char *why; } order;
static SemaphoreHandle_t asked, answered;
static TaskHandle_t helper;
static const esp_partition_t *to;
static size_t at;
static release_t want;
static void (*tell)(int percent);
static mbedtls_sha256_context sha;

static const char *erase(void)
{
    to = esp_ota_get_next_update_partition(0);
    if (!to) return "Install version 8 by cable first."; // still the old division of the flash memory
    if (want.size > to->size) return "It is too big for this board.";
    for (size_t i = 0; i < want.size; i += BLOCK) {
        if (esp_partition_erase_range(to, i, BLOCK) != ESP_OK) return "The board can\2t store it.";
        tell((int)((uint64_t)i * 15 / want.size));
        vTaskDelay(pdMS_TO_TICKS(30)); // lets the screen and Wi-Fi catch up
    }
    return 0;
}
static const char *finish(void)
{
    esp_app_desc_t d;
    if (esp_ota_get_partition_description(to, &d) != ESP_OK || strcmp(d.project_name, esp_app_get_description()->project_name) || atoi(d.version) != want.version) return "This is not the right file.";
    esp_err_t e = esp_ota_set_boot_partition(to); // reads all of it once more and checks it
    if (e != ESP_OK) { ESP_LOGE(TAG, "%s", esp_err_to_name(e)); return "The file is damaged."; }
    return 0;
}
static void task(void *arg)
{
    for (;;) {
        xSemaphoreTake(asked, portMAX_DELAY);
        if (order.what == DO_END) break;
        order.why = order.what == DO_ERASE ? erase() : order.what == DO_FINISH ? finish() : esp_partition_write(to, at, order.data, order.n) == ESP_OK ? 0 : "The board can\2t store it.";
        if (order.what != DO_WRITE) ESP_LOGI(TAG, "stack left %u", (unsigned)uxTaskGetStackHighWaterMark(0));
        xSemaphoreGive(answered);
    }
    xSemaphoreGive(answered);
    vTaskDelete(0);
}
static const char *let(int what, const void *data, size_t n)
{
    order.what = what; order.data = data; order.n = n;
    xSemaphoreGive(asked);
    xSemaphoreTake(answered, portMAX_DELAY);
    return order.why;
}

const char *updater_begin(const release_t *r, void (*progress)(int percent))
{
    want = *r; tell = progress; at = 0;
    if (!asked) { asked = xSemaphoreCreateBinary(); answered = xSemaphoreCreateBinary(); }
    if (!asked || !answered || xTaskCreatePinnedToCore(task, "updater", 5120, 0, 2, &helper, 1) != pdPASS) { helper = 0; return "There isn\2t enough memory."; }
    mbedtls_sha256_init(&sha);
    mbedtls_sha256_starts(&sha, 0);
    return let(DO_ERASE, 0, 0);
}
const char *updater_write(const void *data, size_t n)
{
    if (at + n > want.size) return "This is not the right file.";
    mbedtls_sha256_update(&sha, data, n);
    const char *why = let(DO_WRITE, data, n);
    at += n;
    return why;
}
const char *updater_finish(void)
{
    uint8_t got[32];
    if (at != want.size) return "The download broke off.";
    mbedtls_sha256_finish(&sha, got);
    return memcmp(got, want.sha, 32) ? "The file is damaged." : let(DO_FINISH, 0, 0);
}
void updater_stop(void)
{
    if (!helper) return;
    let(DO_END, 0, 0);
    helper = 0;
    mbedtls_sha256_free(&sha);
}

int updater_failed_version(void)
{
    const esp_partition_t *p = esp_ota_get_last_invalid_partition();
    esp_app_desc_t d;
    return p && esp_ota_get_partition_description(p, &d) == ESP_OK ? atoi(d.version) : 0;
}
void updater_all_well(void)
{
    esp_ota_img_states_t s;
    const esp_partition_t *p = esp_ota_get_running_partition();
    if (esp_ota_get_state_partition(p, &s) != ESP_OK || s != ESP_OTA_IMG_PENDING_VERIFY) return;
    esp_ota_mark_app_valid_cancel_rollback();
    ESP_LOGI(TAG, "the new launcher works and stays");
}
