#include "speaker.h"
#include "board.h"
#include <math.h>
#include <stdatomic.h>
#include <string.h>
#include "driver/gpio.h"
#include "driver/i2s_std.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

// Pins and the chip's start-up order follow Waveshare's V2_15_ES8311 example.
enum { PIN_MCLK = 16, PIN_BCLK = 9, PIN_WS = 45, PIN_OUT = 8, PIN_IN = 10, PIN_AMP = 46 };
#define BLOCK 120 // 5 ms
static const char *TAG = "speaker";
static i2s_chan_handle_t line, ear;
static QueueHandle_t knocks;
static volatile float volume;

/* ---------- speech in and out: rings in PSRAM, one writer and one reader each ---------- */
typedef struct { int16_t *s; unsigned size; atomic_uint in, out; } ring_t; // in and out only grow. size is a power of two
#define SAID 65536            // 2.7 s to play
#define HEARD 65536           // 2.7 s from the microphone, as a memory card may take a while
#define AHEAD (SOUND_HZ / 4)  // so much is there before a voice starts, so that it does not stutter
static ring_t said, heard;
static atomic_bool listening, said_all, running;
static atomic_uint lost;
static TaskHandle_t volatile borrower; // 0: whoever asks
static bool mine(void) { return !borrower || borrower == xTaskGetCurrentTaskHandle(); }
static atomic_uint forget; // everything before this place in said is no longer wanted
static volatile float loudness;
static unsigned filled(ring_t *r) { return atomic_load(&r->in) - atomic_load(&r->out); }
static int put(ring_t *r, const int16_t *s, int n)
{
    unsigned in = atomic_load(&r->in), room = r->size - filled(r);
    if (n > (int)room) n = room;
    for (int i = 0; i < n; i++) r->s[(in + i) & (r->size - 1)] = s[i];
    atomic_store(&r->in, in + n);
    return n;
}
static int take(ring_t *r, int16_t *s, int n)
{
    unsigned out = atomic_load(&r->out), have = filled(r);
    if (n > (int)have) n = have;
    for (int i = 0; i < n; i++) s[i] = r->s[(out + i) & (r->size - 1)];
    atomic_store(&r->out, out + n);
    return n;
}
static void empty(ring_t *r) { atomic_store(&r->out, atomic_load(&r->in)); } // by its reader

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
        { 0x14, 0x1A }, { 0x16, 0x05 }, { 0x17, 0xC8 }, { 0x1C, 0x6A }, // the microphone: 30 dB louder, without the rumble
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
static bool speech(int16_t *out) // adds the voice to what is played. False while there is none
{
    static bool flowing;
    int16_t v[BLOCK];
    if ((int)(atomic_load(&forget) - atomic_load(&said.out)) > 0) { atomic_store(&said.out, atomic_load(&forget)); flowing = false; }
    unsigned have = filled(&said);
    if (!flowing && have && (have >= AHEAD || atomic_load(&said_all))) flowing = true;
    if (!flowing) return have > 0;
    int n = take(&said, v, BLOCK);
    float g = volume * volume * 1.6f;
    for (int i = 0; i < n; i++) { float x = out[i] + v[i] * g; out[i] = x > 32000 ? 32000 : x < -32000 ? -32000 : x; }
    if (n < BLOCK) flowing = false; // over, or the network was too slow: then it collects some more first
    return true;
}
static void listen(int *skip)
{
    static int16_t in[BLOCK * 2]; // left, right, left, ... the chip sends its one microphone on both
    static float low;
    size_t r;
    while (i2s_channel_read(ear, in, sizeof in, &r, 0) == ESP_OK && r) {
        int n = r / 4;
        for (int i = 0; i < n; i++) in[i] = (in[2 * i] + in[2 * i + 1]) / 2;
        if (*skip > 0) { *skip -= n; low = 0; continue; }
        float sum = 0;
        for (int i = 0; i < n; i++) sum += (float)in[i] * in[i];
        float v = sqrtf(sum / n) / 32768;
        low = v > low ? v : low + (v - low) * .04f; // up at once, down slowly
        loudness = low;
        n -= put(&heard, in, n);
        if (n) atomic_fetch_add(&lost, n);
    }
}
static void player(void *arg)
{
    static int16_t out[BLOCK];
    static int64_t rings; // the alarm sounds until then
    knock_t k;
    for (;;) {
        xQueuePeek(knocks, &k, portMAX_DELAY);
        if (volume <= 0 && !atomic_load(&listening)) { while (xQueueReceive(knocks, &k, 0)) {} empty(&said); continue; }
        if (i2s_channel_enable(line) != ESP_OK) { xQueueReset(knocks); continue; }
        i2s_channel_enable(ear);
        atomic_store(&running, true);
        quiet_blocks(2);
        bool ok = chip_on(), amp = false, was = false;
        int skip = 0;
        quiet_blocks(10); // let the output settle before the amplifier hears it
        if (!ok) ESP_LOGW(TAG, "sound chip not answering");
        for (int64_t last = esp_timer_get_time(); esp_timer_get_time() - last < 1500000;) {
            bool on = atomic_load(&listening), loud = volume > 0 && (!on || esp_timer_get_time() < rings); // the microphone would hear the speaker. The alarm is worth it
            if (loud != amp) { amp = loud; if (amp) quiet_blocks(1); gpio_set_level(PIN_AMP, amp); if (amp) quiet_blocks(4); }
            if (on && !was) skip = SOUND_HZ / 10; // until the filters and the amplifier have settled
            was = on;
            if (on) { listen(&skip); last = esp_timer_get_time(); }
            while (xQueueReceive(knocks, &k, 0)) { last = esp_timer_get_time(); if (k.pitch > 0) { if (!on) sound_knock(&k); } else { sound_chime(k.pitch == 0); rings = k.pitch == 0 ? last + 1900000 : 0; } }
            if (sound_mix(out, BLOCK, volume)) last = esp_timer_get_time();
            if (speech(out)) last = esp_timer_get_time();
            size_t w;
            if (i2s_channel_write(line, out, sizeof out, &w, 50) != ESP_OK) vTaskDelay(1);
        }
        atomic_store(&running, false);
        gpio_set_level(PIN_AMP, 0);
        vTaskDelay(pdMS_TO_TICKS(10));
        chip_off();
        i2s_channel_disable(ear);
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
        .gpio_cfg = { .mclk = PIN_MCLK, .bclk = PIN_BCLK, .ws = PIN_WS, .dout = PIN_OUT, .din = PIN_IN },
    };
    i2s_std_config_t m = s; // the microphone in stereo: "mono" with the default of both slots gives every moment twice, so speech at half speed
    m.slot_cfg = (i2s_std_slot_config_t)I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
    QueueHandle_t q = xQueueCreate(24, sizeof(knock_t));
    said.size = SAID; heard.size = HEARD;
    said.s = alloc(SAID * 2); heard.s = alloc(HEARD * 2);
    if (!q || !said.s || !heard.s || !board_codec_found() || i2s_new_channel(&c, &line, &ear) != ESP_OK || i2s_channel_init_std_mode(line, &s) != ESP_OK
        || i2s_channel_init_std_mode(ear, &m) != ESP_OK || !sound_init(alloc)) { ESP_LOGW(TAG, "no sound"); return; }
    knocks = q;
    if (xTaskCreatePinnedToCore(player, "speaker", 3584, NULL, 12, NULL, 0) != pdPASS) knocks = 0;
}
void speaker_volume(float v) { volume = v; }
void speaker_knock(const knock_t *k) { if (knocks && volume > 0) xQueueSend(knocks, k, 0); }
void speaker_chime(bool on) { speaker_knock(&(knock_t){ .pitch = on ? 0 : -1 }); }
void speaker_wake(void) { speaker_knock(&(knock_t){ .pitch = 1 }); } // too soft to hear
static void start(void) { xQueueSend(knocks, &(knock_t){ .pitch = 1 }, 0); }

void speaker_listen(bool on)
{
    if (!knocks || !mine()) return;
    if (on && !atomic_load(&listening)) { empty(&heard); loudness = 0; atomic_store(&lost, 0); } // nobody else reads or writes it now
    atomic_store(&listening, on);
    if (on) start();
}
bool speaker_heard(int16_t *out, int n) { return knocks && mine() && filled(&heard) >= (unsigned)n && take(&heard, out, n) == n; }
float speaker_loudness(void) { return loudness; }
static bool audible(void) { return volume > 0 || (borrower && atomic_load(&running)); } // a recording goes on when the volume is turned down
int speaker_say(const int16_t *s, int n)
{
    if (!knocks || !mine() || !audible()) return n; // nothing to hear, but the answer still goes on
    atomic_store(&said_all, false);
    n = put(&said, s, n);
    if (!atomic_load(&running)) start(); // called often enough to try again
    return n;
}
void speaker_said(void) { if (mine()) atomic_store(&said_all, true); }
void speaker_hush(void) { if (mine()) atomic_store(&forget, atomic_load(&said.in)); }
bool speaker_saying(void) { return knocks && mine() && audible() && filled(&said) > 0 && atomic_load(&said.in) != atomic_load(&forget); }
int speaker_waiting(void)
{
    const unsigned in = atomic_load(&said.in), a = in - atomic_load(&said.out), b = in - atomic_load(&forget);
    return a < b ? a : b;
}
unsigned speaker_lost(void) { return atomic_load(&lost); }
void speaker_borrow(bool on)
{
    if (!on && borrower != xTaskGetCurrentTaskHandle()) return;
    if (on) borrower = xTaskGetCurrentTaskHandle();
    atomic_store(&listening, false);
    speaker_hush();
    if (!on) borrower = 0;
}
bool speaker_lent(void) { return borrower; }
