// CO5300 display and CST820 touch on the Waveshare ESP32-S3-Touch-AMOLED-1.8 V2.
#pragma once
#include "esp_err.h"
#include "glass.h"

#define STRIP_PX 7360 // 20 full-width lines; one DMA transfer must stay under 32 KB
#define NBUF 6

esp_err_t board_init(bool *is_v1, bool *has_touch); // reset lines, I2C, revision check
esp_err_t panel_init(int mhz);
esp_err_t panel_set_clock(int mhz);
void panel_begin(void);                                    // start of a frame
void panel_send(int slot, const rect_t *r, const uint16_t *px); // queue one strip, big-endian pixels
uint32_t panel_end(void);                                  // wait for the bus, returns its busy time in us
void panel_wait_free(int slot);                            // block until the slot's transfer has finished
bool touch_pressed(void);                                  // finger or BOOT button
