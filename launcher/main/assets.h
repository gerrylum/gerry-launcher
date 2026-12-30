// Written by tools/assets.js. App icons come in 20 sizes each, 40 to 78 px in steps of 2.
#pragma once
enum { IMG_APP_WEATHER = 0, IMG_APP_TIMER = 20, IMG_APP_VOICE = 40, IMG_APP_SETTINGS = 60, IMG_APP_ASSISTANT = 80, IMG_WIFI_W = 100, IMG_WIFI_K = 101, IMG_BT_W = 102, IMG_BT_K = 103, IMG_BELL_W = 104, IMG_BELL_K = 105, IMG_SUN = 106, IMG_VOL = 107, IMG_MIC = 108, IMG_THUMB = 109, IMG_SKY_SUN = 112, IMG_SKY_SUN_96 = 113, IMG_SKY_MOON = 114, IMG_SKY_MOON_96 = 115, IMG_SKY_SUNB = 116, IMG_SKY_SUNB_96 = 117, IMG_SKY_MOONB = 118, IMG_SKY_MOONB_96 = 119, IMG_SKY_CLOUD = 120, IMG_SKY_CLOUD_96 = 121, IMG_SKY_RAIN = 122, IMG_SKY_RAIN_96 = 123, IMG_SKY_SNOW = 124, IMG_SKY_SNOW_96 = 125, IMG_SKY_BOLT = 126, IMG_SKY_BOLT_96 = 127, IMG_SKY_FOG = 128, IMG_SKY_FOG_96 = 129, IMG_COUNT = 130 };
#define DIGITS 11 // 0 to 9 and the colon
#define FONTS 17
#define F20_5 0
#define F20_6 1
#define F21_5 2
#define F21_6 3
#define F22_5 4
#define F22_6 5
#define F22_7 6
#define F23_5 7
#define F23_6 8
#define F24_6 9
#define F25_6 10
#define F26_6 11
#define F28_7 12
#define F30_7 13
#define F50_6 14
#define F68_6 15
#define F104_6 16
#define APPS 5
static const struct { const char *name; uint8_t r, g, b, a; } APP[APPS] = {
    { "Weather", 10, 28, 53, 168 },
    { "Timer", 58, 29, 12, 168 },
    { "Recorder", 53, 20, 16, 168 },
    { "Settings", 22, 24, 27, 168 },
    { "Assistant", 19, 20, 54, 168 },
};
