// CO5300 display on the Waveshare ESP32-S3-Touch-AMOLED-1.8 V2.
#pragma once
#include "esp_err.h"
#include "glass.h"

#define STRIP_PX 7360 // 20 full-width lines; one DMA transfer must stay under 32 KB
#define NBUF 5

esp_err_t panel_init(int mhz);
esp_err_t panel_set_clock(int mhz);
void panel_begin(void);                                    // start of a frame
void panel_send(int slot, const rect_t *r, const uint16_t *px); // queue one strip, big-endian pixels
uint32_t panel_end(void);                                  // wait for the bus, returns its busy time in us
void panel_wait_free(int slot);                            // block until the slot's transfer has finished
void panel_give_back(int slot);
void panel_brightness(uint8_t v);
void panel_power(bool on);                                 // display sleep and wake
