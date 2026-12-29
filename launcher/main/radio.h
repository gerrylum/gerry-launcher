// The Wi-Fi radio as a station. All calls come from the network task.
#pragma once
#include "online.h"
#include "esp_err.h"

enum { RADIO_UP = 1, RADIO_DOWN = 2, RADIO_SCANNED = 4 }; // bits passed to the callback: got an address, lost or failed, scan finished
esp_err_t radio_init(void (*on_event)(int bit));
esp_err_t radio_power(bool on);
esp_err_t radio_join(const char *ssid, const char *password); // tries once, then RADIO_UP or RADIO_DOWN
void radio_leave(void);                                       // no event follows
esp_err_t radio_scan(void);
int radio_networks(ap_t *out, int max);                       // after RADIO_SCANNED. Strongest first, each name once
int radio_problem(void);                                      // NET_BAD_PASSWORD, NET_NOT_FOUND or NET_FAILED after RADIO_DOWN
