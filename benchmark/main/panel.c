#include "panel.h"
#include <string.h>
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/spi_master.h"
#include "esp_attr.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

// Pins and start-up order follow Waveshare's V2 examples.
enum { PIN_D0 = 4, PIN_D1 = 5, PIN_D2 = 6, PIN_D3 = 7, PIN_CLK = 11, PIN_CS = 12, PIN_SDA = 15, PIN_SCL = 14, PIN_BOOT = 0 };
enum { ADDR_EXPANDER = 0x20, ADDR_TOUCH_V2 = 0x15, ADDR_TOUCH_V1 = 0x38 };
#define COL_OFFSET 16

static const char *TAG = "panel";
static spi_device_handle_t dev;
static i2c_master_dev_handle_t touch;
static SemaphoreHandle_t freed[NBUF];
static spi_transaction_t tr[NBUF][3];
static int queued[NBUF];
static int16_t last_x0, last_x1;
static volatile int64_t t_start;
static volatile uint32_t busy_us;

static void IRAM_ATTR on_start(spi_transaction_t *t) { t_start = esp_timer_get_time(); }
static void IRAM_ATTR on_done(spi_transaction_t *t)
{
    busy_us += (uint32_t)(esp_timer_get_time() - t_start);
    int slot = (int)t->user - 1;
    if (slot >= 0) {
        BaseType_t woke = pdFALSE;
        xSemaphoreGiveFromISR(freed[slot], &woke);
        if (woke) portYIELD_FROM_ISR();
    }
}

esp_err_t board_init(bool *is_v1, bool *has_touch)
{
    i2c_master_bus_handle_t bus;
    const i2c_master_bus_config_t bc = { .i2c_port = I2C_NUM_0, .sda_io_num = PIN_SDA, .scl_io_num = PIN_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt = 7, .flags.enable_internal_pullup = true };
    ESP_RETURN_ON_ERROR(i2c_new_master_bus(&bc, &bus), TAG, "I2C");
    i2c_master_dev_handle_t ex;
    i2c_device_config_t dc = { .device_address = ADDR_EXPANDER, .scl_speed_hz = 400000 };
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(bus, &dc, &ex), TAG, "expander");
    // Outputs 0, 1, 2 and 6 hold display and touch in reset. Set levels before direction.
    const uint8_t low[] = { 1, 0xB8 }, dir[] = { 3, 0xB8 }, high[] = { 1, 0xFF };
    ESP_RETURN_ON_ERROR(i2c_master_transmit(ex, low, 2, 100), TAG, "expander write");
    ESP_RETURN_ON_ERROR(i2c_master_transmit(ex, dir, 2, 100), TAG, "expander write");
    vTaskDelay(pdMS_TO_TICKS(20));
    ESP_RETURN_ON_ERROR(i2c_master_transmit(ex, high, 2, 100), TAG, "expander write");
    vTaskDelay(pdMS_TO_TICKS(150));
    *is_v1 = i2c_master_probe(bus, ADDR_TOUCH_V1, 50) == ESP_OK;
    *has_touch = false;
    for (int i = 0; i < 5 && !*is_v1 && !*has_touch; i++) *has_touch = i2c_master_probe(bus, ADDR_TOUCH_V2, 50) == ESP_OK;
    if (*has_touch) {
        dc.device_address = ADDR_TOUCH_V2;
        ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(bus, &dc, &touch), TAG, "touch");
    }
    return gpio_config(&(gpio_config_t){ .pin_bit_mask = 1ULL << PIN_BOOT, .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE });
}

bool touch_pressed(void)
{
    if (!gpio_get_level(PIN_BOOT)) return true;
    uint8_t reg = 0x02, n = 0;
    return touch && i2c_master_transmit_receive(touch, &reg, 1, &n, 1, 20) == ESP_OK && (n & 0x0F) > 0 && (n & 0x0F) < 6;
}

static void command(uint8_t c, const void *data, int len)
{
    spi_transaction_t t = { .flags = len ? SPI_TRANS_USE_TXDATA : 0, .cmd = 0x02, .addr = (uint32_t)c << 8, .length = len * 8 }; // the driver rejects TXDATA with no data
    if (len) memcpy(t.tx_data, data, len);
    ESP_ERROR_CHECK(spi_device_polling_transmit(dev, &t));
}
static void command1(uint8_t c, uint8_t v) { command(c, &v, 1); }

esp_err_t panel_set_clock(int mhz)
{
    if (dev) ESP_RETURN_ON_ERROR(spi_bus_remove_device(dev), TAG, "remove");
    const spi_device_interface_config_t c = { .command_bits = 8, .address_bits = 24, .mode = 0, .clock_speed_hz = mhz * 1000000,
        .spics_io_num = PIN_CS, .queue_size = NBUF * 3, .flags = SPI_DEVICE_HALFDUPLEX | SPI_DEVICE_NO_DUMMY, .pre_cb = on_start, .post_cb = on_done };
    ESP_RETURN_ON_ERROR(spi_bus_add_device(SPI2_HOST, &c, &dev), TAG, "device");
    int khz = 0;
    spi_device_get_actual_freq(dev, &khz);
    ESP_LOGI(TAG, "display bus %d kHz", khz);
    return ESP_OK;
}

esp_err_t panel_init(int mhz)
{
    const spi_bus_config_t b = { .data0_io_num = PIN_D0, .data1_io_num = PIN_D1, .data2_io_num = PIN_D2, .data3_io_num = PIN_D3, .sclk_io_num = PIN_CLK,
        .data4_io_num = -1, .data5_io_num = -1, .data6_io_num = -1, .data7_io_num = -1,
        .max_transfer_sz = STRIP_PX * 2 + 16, .flags = SPICOMMON_BUSFLAG_MASTER | SPICOMMON_BUSFLAG_QUAD };
    ESP_RETURN_ON_ERROR(spi_bus_initialize(SPI2_HOST, &b, SPI_DMA_CH_AUTO), TAG, "bus");
    for (int i = 0; i < NBUF; i++) {
        freed[i] = xSemaphoreCreateBinary();
        xSemaphoreGive(freed[i]);
    }
    ESP_RETURN_ON_ERROR(panel_set_clock(mhz), TAG, "clock");
    command(0x01, 0, 0);            // software reset
    vTaskDelay(pdMS_TO_TICKS(200));
    command(0x11, 0, 0);            // sleep out
    vTaskDelay(pdMS_TO_TICKS(120));
    command1(0xFE, 0x00);
    command1(0xC4, 0x80);           // QSPI mode
    command1(0x3A, 0x55);           // 16-bit pixels
    command1(0x53, 0x20);
    command1(0x63, 0xFF);
    command1(0x36, 0x00);           // RGB order
    command(0x20, 0, 0);            // no inversion
    command(0x29, 0, 0);            // display on
    command1(0x51, 0xD0);           // brightness
    command1(0x58, 0x00);
    vTaskDelay(pdMS_TO_TICKS(10));
    return ESP_OK;
}

void panel_begin(void) { busy_us = 0; last_x0 = last_x1 = -1; }
void panel_wait_free(int slot) { xSemaphoreTake(freed[slot], portMAX_DELAY); }

static void reclaim(int slot)
{
    spi_transaction_t *t;
    for (; queued[slot]; queued[slot]--) ESP_ERROR_CHECK(spi_device_get_trans_result(dev, &t, portMAX_DELAY));
}
static void window(spi_transaction_t *t, uint8_t c, int a, int b)
{
    *t = (spi_transaction_t){ .flags = SPI_TRANS_USE_TXDATA, .cmd = 0x02, .addr = (uint32_t)c << 8, .length = 32, .tx_data = { a >> 8, a, b >> 8, b } };
    ESP_ERROR_CHECK(spi_device_queue_trans(dev, t, portMAX_DELAY));
}
void panel_send(int slot, const rect_t *r, const uint16_t *px)
{
    reclaim(slot); // descriptors of this slot's previous strip
    int n = 0;
    if (r->x0 != last_x0 || r->x1 != last_x1) {
        window(&tr[slot][n++], 0x2A, r->x0 + COL_OFFSET, r->x1 - 1 + COL_OFFSET);
        last_x0 = r->x0; last_x1 = r->x1;
    }
    window(&tr[slot][n++], 0x2B, r->y0, r->y1 - 1);
    tr[slot][n] = (spi_transaction_t){ .flags = SPI_TRANS_MODE_QIO, .cmd = 0x32, .addr = 0x2C00,
        .length = (size_t)(r->x1 - r->x0) * (r->y1 - r->y0) * 16, .tx_buffer = px, .user = (void *)(slot + 1) };
    ESP_ERROR_CHECK(spi_device_queue_trans(dev, &tr[slot][n++], portMAX_DELAY));
    queued[slot] = n;
}
uint32_t panel_end(void)
{
    // Results come back in the order they were queued, so any slot order drains them all.
    for (int i = 0; i < NBUF; i++) reclaim(i);
    return busy_us;
}
