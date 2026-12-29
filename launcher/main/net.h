// The network task: keeps Wi-Fi joined, sets the clock from the internet and fetches the weather.
#pragma once
#include "online.h"

typedef struct { char ssid[33], password[65]; } login_t;
void net_start(const login_t *known, const town_t *town, int utc_offset); // known->ssid may be ""
void net_power(bool on);                                  // off: radio off
void net_ask(int cmd, const char *a, const char *b);      // from the screens, never waits
bool net_read(net_t *out);                                // copies the state if it changed since the last call
void net_town(const town_t *t);                           // before CMD_WEATHER
bool net_login(login_t *out);                             // true once after a login worked or was forgotten, to be stored
void net_zone(int id);                                    // a time zone chosen by hand, or 0
void net_look_daily(bool on);                             // for a new launcher
bool net_clock_changed(int *utc_offset);                  // true once after the internet set the clock
