// Everything on the I2C bus of the Waveshare ESP32-S3-Touch-AMOLED-1.8 V2: reset lines, touch, motion sensor, clock chip, battery, sound chip.
#pragma once
#include <stdbool.h>
#include <time.h>
#include "esp_err.h"

typedef struct { bool v1, touch, motion, clock, power; } board_t; // which chips answered
esp_err_t board_init(board_t *b);
bool board_touch(int *x, int *y);          // finger on the glass?
bool board_button(void);                   // BOOT held down?
bool board_accel(float g[3]);              // in screen terms: x right side down, y bottom edge down, z
bool board_get_time(struct tm *t);         // false if the clock chip lost power
void board_set_time(const struct tm *t);
bool board_codec_found(void);              // the sound chip
bool board_codec(int reg, int value);      // writes one of its registers
bool board_battery(int *percent, bool *charging, bool *usb); // percent is -1 without a battery
