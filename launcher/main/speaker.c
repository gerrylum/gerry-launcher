#include "speaker.h"
#include "board.h"
#include "driver/gpio.h"
#include "driver/i2s_std.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

// Pins and the chip's start-up order follow Waveshare's V2_15_ES8311 example.
enum { PIN_MCLK = 16, PIN_BCLK = 9, PIN_WS = 45, PIN_OUT = 8, PIN_AMP = 46 };
#define BLOCK 120 // 5 ms
static const char *TAG = "speaker";
static i2s_chan_handle_t line;
static QueueHandle_t knocks;
static volatile float volume;

static bool chip(const uint8_t (*r)[2], int n)
{
    bool ok = true;
    for (int i = 0; i < n; i++) ok = board_codec(r[i][0], r[i][1]) && ok;
    return ok;
}
static bool chip_on(void)
{
    static const uint8_t R[][2] = {
        { 0x00, 0x1F }, { 0x00, 0x00 }, { 0x00, 0x80 },                 // restart
        { 0x01, 0x3F }, { 0x02, 0x00 }, { 0x03, 0x10 }, { 0x04, 0x10 }, // clocks for a master clock of 256 times the sample rate
        { 0x05, 0x00 }, { 0x06, 0x03 }, { 0x07, 0x00 }, { 0x08, 0xFF },
        { 0x09, 0x0C }, { 0x0A, 0x0C },                                 // 16 bits, I2S format
        { 0x0D, 0x01 }, { 0x0E, 0x02 }, { 0x12, 0x00 }, { 0x13, 0x10 }, // analog parts and the output on
        { 0x37, 0x08 }, { 0x32, 0xBF },                                 // no equalizer, 0 dB: the volume is in the mix
    };
    return chip(R, sizeof R / 2);
}
static void chip_off(void)
{
    static const uint8_t R[][2] = { { 0x32, 0x00 }, { 0x12, 0x02 }, { 0x0E, 0x6A }, { 0x0D, 0xFC }, { 0x00, 0x1F } }; // as after power-on
    chip(R, sizeof R / 2);
}
static void quiet_blocks(int n)
{
    static const int16_t none[BLOCK];
    size_t w;
    while (n--) i2s_channel_write(line, none, sizeof none, &w, 50);
}
static void player(void *arg)
{
    static int16_t out[BLOCK];
    knock_t k;
    for (;;) {
        xQueuePeek(knocks, &k, portMAX_DELAY);
        if (volume <= 0) { while (xQueueReceive(knocks, &k, 0)) {} continue; }
        if (i2s_channel_enable(line) != ESP_OK) { xQueueReset(knocks); continue; }
        quiet_blocks(2);
        bool ok = chip_on();
        quiet_blocks(10); // let the output settle before the amplifier hears it
        gpio_set_level(PIN_AMP, 1);
        quiet_blocks(4);
        if (!ok) ESP_LOGW(TAG, "sound chip not answering");
        for (int64_t heard = esp_timer_get_time(); esp_timer_get_time() - heard < 1500000;) {
            while (xQueueReceive(knocks, &k, 0)) { heard = esp_timer_get_time(); sound_knock(&k); }
            if (sound_mix(out, BLOCK, volume)) heard = esp_timer_get_time();
            size_t w;
            if (i2s_channel_write(line, out, sizeof out, &w, 50) != ESP_OK) vTaskDelay(1);
        }
        gpio_set_level(PIN_AMP, 0);
        vTaskDelay(pdMS_TO_TICKS(10));
        chip_off();
        i2s_channel_disable(line);
    }
}
void speaker_init(void *(*alloc)(size_t))
{
    gpio_set_level(PIN_AMP, 0);
    gpio_config(&(gpio_config_t){ .pin_bit_mask = 1ULL << PIN_AMP, .mode = GPIO_MODE_OUTPUT });
    gpio_set_level(PIN_AMP, 0);
    i2s_chan_config_t c = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    c.dma_desc_num = 4; c.dma_frame_num = BLOCK; c.auto_clear = true; // 20 ms ahead
    const i2s_std_config_t s = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(SOUND_HZ),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = { .mclk = PIN_MCLK, .bclk = PIN_BCLK, .ws = PIN_WS, .dout = PIN_OUT, .din = I2S_GPIO_UNUSED },
    };
    QueueHandle_t q = xQueueCreate(24, sizeof(knock_t));
    if (!q || !board_codec_found() || i2s_new_channel(&c, &line, 0) != ESP_OK || i2s_channel_init_std_mode(line, &s) != ESP_OK || !sound_init(alloc)) { ESP_LOGW(TAG, "no sound"); return; }
    knocks = q;
    if (xTaskCreatePinnedToCore(player, "speaker", 3584, NULL, 12, NULL, 0) != pdPASS) knocks = 0;
}
void speaker_volume(float v) { volume = v; }
void speaker_knock(const knock_t *k) { if (knocks && volume > 0) xQueueSend(knocks, k, 0); }
void speaker_wake(void) { speaker_knock(&(knock_t){ .pitch = 1 }); } // too soft to hear
