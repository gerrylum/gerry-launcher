#include "board.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// Pins, addresses and start-up order follow Waveshare's V2 examples.
enum { PIN_SDA = 15, PIN_SCL = 14, PIN_BOOT = 0 };
enum { ADDR_TOUCH_V2 = 0x15, ADDR_EXPANDER = 0x20, ADDR_CODEC = 0x18, ADDR_POWER = 0x34, ADDR_TOUCH_V1 = 0x38, ADDR_CLOCK = 0x51, ADDR_MOTION = 0x6B };
static const char *TAG = "board";
static i2c_master_bus_handle_t bus;
static i2c_master_dev_handle_t touch, motion, rtc, power, codec;

static i2c_master_dev_handle_t device(int addr)
{
    i2c_master_dev_handle_t d = 0;
    if (i2c_master_probe(bus, addr, 50) != ESP_OK) return 0;
    i2c_master_bus_add_device(bus, &(i2c_device_config_t){ .device_address = addr, .scl_speed_hz = 400000 }, &d);
    return d;
}
static bool rd(i2c_master_dev_handle_t d, uint8_t reg, uint8_t *v, int n) { return d && i2c_master_transmit_receive(d, &reg, 1, v, n, 20) == ESP_OK; }
static bool wr(i2c_master_dev_handle_t d, uint8_t reg, uint8_t v) { return d && i2c_master_transmit(d, (uint8_t[]){ reg, v }, 2, 20) == ESP_OK; }

esp_err_t board_init(board_t *b)
{
    *b = (board_t){ 0 };
    if (!bus) {
        const i2c_master_bus_config_t c = { .i2c_port = I2C_NUM_0, .sda_io_num = PIN_SDA, .scl_io_num = PIN_SCL,
            .clk_source = I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt = 7, .flags.enable_internal_pullup = true };
        ESP_RETURN_ON_ERROR(i2c_new_master_bus(&c, &bus), TAG, "I2C");
    }
    i2c_master_dev_handle_t ex = device(ADDR_EXPANDER);
    if (!ex) return ESP_ERR_NOT_FOUND;
    // Outputs 0, 1, 2 and 6 hold display and touch in reset. Set levels before direction.
    bool ok = wr(ex, 1, 0xB8) && wr(ex, 3, 0xB8);
    vTaskDelay(pdMS_TO_TICKS(20));
    ok = ok && wr(ex, 1, 0xFF);
    ok = ok && wr(ex, 3, 0x38); // output 7 stays high too, as in Waveshare's V2 memory card example
    if (!ok) return ESP_FAIL;
    vTaskDelay(pdMS_TO_TICKS(150));
    b->v1 = i2c_master_probe(bus, ADDR_TOUCH_V1, 50) == ESP_OK;
    for (int i = 0; i < 5 && !b->v1 && !touch; i++) touch = device(ADDR_TOUCH_V2);
    wr(touch, 0xFE, 1); // do not fall asleep, so the first touch is never missed
    motion = device(ADDR_MOTION);
    uint8_t id = 0;
    if (motion && rd(motion, 0x00, &id, 1) && id == 0x05) {
        wr(motion, 0x02, 0x60); // registers count up while reading
        wr(motion, 0x03, 0x16); // 4 g, 125 readings a second
        wr(motion, 0x08, 0x01); // accelerometer only
    } else motion = 0;
    rtc = device(ADDR_CLOCK);
    power = device(ADDR_POWER);
    codec = device(ADDR_CODEC);
    b->touch = touch; b->motion = motion; b->clock = rtc; b->power = power;
    esp_log_level_set("i2c.master", ESP_LOG_NONE); // a resting touch chip may not answer, which is fine
    return gpio_config(&(gpio_config_t){ .pin_bit_mask = 1ULL << PIN_BOOT, .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE });
}

bool board_touch(int *x, int *y)
{
    uint8_t v[5];
    if (!rd(touch, 0x02, v, 5) || !(v[0] & 15) || (v[0] & 15) > 5) return false;
    *x = (v[1] & 15) << 8 | v[2];
    *y = (v[3] & 15) << 8 | v[4];
    return true;
}
bool board_button(void) { return !gpio_get_level(PIN_BOOT); }

bool board_accel(float g[3])
{
    uint8_t v[6];
    if (!rd(motion, 0x35, v, 6)) return false;
    float a[3];
    for (int i = 0; i < 3; i++) a[i] = (int16_t)(v[i * 2] | v[i * 2 + 1] << 8) / 8192.f;
    g[0] = -a[1]; g[1] = a[0]; g[2] = a[2]; // the way Waveshare's rolling ball demo maps it
    return true;
}

bool board_codec_found(void) { return codec; }
bool board_codec(int reg, int value) { return wr(codec, reg, value); }

static int bcd(uint8_t v) { return (v >> 4) * 10 + (v & 15); }
static uint8_t to_bcd(int v) { return v / 10 << 4 | v % 10; }
bool board_get_time(struct tm *t)
{
    uint8_t v[7];
    if (!rd(rtc, 0x04, v, 7) || v[0] & 0x80) return false; // top bit: the clock had stopped
    *t = (struct tm){ .tm_sec = bcd(v[0] & 0x7F), .tm_min = bcd(v[1] & 0x7F), .tm_hour = bcd(v[2] & 0x3F), .tm_mday = bcd(v[3] & 0x3F), .tm_mon = bcd(v[5] & 0x1F) - 1, .tm_year = bcd(v[6]) + 100 };
    return t->tm_mon >= 0 && t->tm_mon < 12 && t->tm_mday > 0 && t->tm_mday < 32 && t->tm_hour < 24 && t->tm_min < 60 && t->tm_sec < 60;
}
void board_set_time(const struct tm *t)
{
    if (!rtc) return;
    uint8_t c = 0;
    rd(rtc, 0x00, &c, 1);
    c &= 0x05; // keep the crystal and correction settings, 24-hour mode
    wr(rtc, 0x00, c | 0x20); // stop while setting
    const uint8_t v[8] = { 0x04, to_bcd(t->tm_sec), to_bcd(t->tm_min), to_bcd(t->tm_hour), to_bcd(t->tm_mday), t->tm_wday, to_bcd(t->tm_mon + 1), to_bcd(t->tm_year % 100) };
    i2c_master_transmit(rtc, v, sizeof v, 20);
    wr(rtc, 0x00, c);
}

bool board_battery(int *percent, bool *charging, bool *usb)
{
    uint8_t s[2], p;
    if (!rd(power, 0x00, s, 2)) return false;
    *usb = s[0] & 0x20;
    *percent = -1;
    *charging = false;
    if (s[0] & 0x08 && rd(power, 0xA4, &p, 1) && p <= 100) { *percent = p; *charging = *usb && (s[1] & 7) < 4; }
    return true;
}
