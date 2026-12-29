// What the launcher knows about the network and the weather. ui.c only reads it; net.c fills it in.
#pragma once
#include <stdbool.h>
#include <stdint.h>

enum { NET_OFF, NET_IDLE, NET_JOINING, NET_ON, NET_BAD_PASSWORD, NET_NOT_FOUND, NET_FAILED }; // idle: no network chosen
enum { FIND_NONE, FIND_BUSY, FIND_DONE, FIND_FAILED };
#define MAX_APS 15
#define MAX_TOWNS 5
#define HOURS 6
typedef struct { char ssid[33]; int8_t rssi; bool open, saved; } ap_t; // rssi 0: a saved one that is not here
#define MAX_LOGINS 6
typedef struct { char ssid[33], password[65]; } login_t;
typedef struct { int n; login_t login[MAX_LOGINS]; } logins_t; // the one used last first
typedef struct { char name[30], area[36]; float lat, lon; bool fahrenheit; } town_t; // name "" is no town
typedef struct { float temp, high, low, wind; int code; bool day; int hour[HOURS], tenths[HOURS], hours; } weather_t; // degrees C (the hours in tenths), km/h, WMO weather code
#define NOTES 4
#define VERSION_NAME 12
typedef struct { int version; char name[VERSION_NAME]; uint32_t size; uint8_t sha[32]; char note[NOTES][40]; } release_t; // a launcher on GitHub. version: the build number, which decides what is newer. name: what people see, like 1.0.0
enum { UP_NONE, UP_LOOKING, UP_LATEST, UP_FOUND, UP_LOADING, UP_READY, UP_FAILED }; // ready: installed, starts with the next restart
typedef struct { int state, percent; release_t release; const char *why; } update_t; // release.version is 0 while none is known
typedef struct {
    int state, find, naps, ntowns;
    bool scanning, has_weather, weather_failed;
    char ssid[33];          // the network in use or being tried
    ap_t ap[MAX_APS];       // strongest first, then the saved ones that are not here
    town_t town[MAX_TOWNS]; // search results
    weather_t weather;
    int weather_hour, weather_min; // local time of the last update
    int age_min;            // minutes since then
    update_t update;
} net_t;

enum { CMD_SCAN, CMD_JOIN, CMD_FORGET, CMD_FIND, CMD_WEATHER, CMD_LOOK, CMD_UPDATE, CMD_STOP }; // scan; ssid + password, or no password for a saved one; ssid; town name; the chosen town changed; is there a new launcher; install it; stop that

// weather.c: reading the answers of api.open-meteo.com and geocoding-api.open-meteo.com
bool read_weather(const char *json, weather_t *w, int *utc_offset);
int read_towns(const char *json, town_t *out, int max); // -1 if this is not an answer
void plain_text(char *out, const char *utf8, int size); // letters the launcher's font has
void url_text(char *out, const char *s, int size);
// logins.c
int logins_find(const logins_t *l, const char *ssid); // -1 if it is not saved
void logins_remove(logins_t *l, const char *ssid);
bool logins_first(logins_t *l, const login_t *a);
bool logins_sound(const logins_t *l);
// release.c
bool read_release(const char *text, release_t *r);
// zones.c: 0 is no zone, which means that the weather's town decides
int zone_count(void);
int zone_id(int i);
const char *zone_name(int id);
int zone_offset(int id, int64_t utc);
