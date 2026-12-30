// Written by tools/assets.js. App icons come in 20 sizes each, 40 to 78 px in steps of 2.
#pragma once
enum { IMG_APP_MUSIC = 0, IMG_APP_WEATHER = 20, IMG_APP_TIMER = 40, IMG_APP_ACTIVITY = 60, IMG_APP_LIGHTS = 80, IMG_APP_VOICE = 100, IMG_APP_CALENDAR = 120, IMG_APP_LEVEL = 140, IMG_APP_SETTINGS = 160, IMG_APP_ASSISTANT = 180, IMG_WIFI_W = 200, IMG_WIFI_K = 201, IMG_BT_W = 202, IMG_BT_K = 203, IMG_BELL_W = 204, IMG_BELL_K = 205, IMG_SUN = 206, IMG_VOL = 207, IMG_ART_80 = 208, IMG_ART_144 = 209, IMG_PREV = 210, IMG_NEXT = 211, IMG_PLAY = 212, IMG_PAUSE = 213, IMG_LAMP_W = 214, IMG_LAMP_K = 215, IMG_MIC = 216, IMG_THUMB = 217, IMG_SKY_SUN = 220, IMG_SKY_SUN_96 = 221, IMG_SKY_MOON = 222, IMG_SKY_MOON_96 = 223, IMG_SKY_SUNB = 224, IMG_SKY_SUNB_96 = 225, IMG_SKY_MOONB = 226, IMG_SKY_MOONB_96 = 227, IMG_SKY_CLOUD = 228, IMG_SKY_CLOUD_96 = 229, IMG_SKY_RAIN = 230, IMG_SKY_RAIN_96 = 231, IMG_SKY_SNOW = 232, IMG_SKY_SNOW_96 = 233, IMG_SKY_BOLT = 234, IMG_SKY_BOLT_96 = 235, IMG_SKY_FOG = 236, IMG_SKY_FOG_96 = 237, IMG_COUNT = 238 };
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
#define APPS 10
static const struct { const char *name; uint8_t r, g, b, a; } APP[APPS] = {
    { "Music", 50, 12, 23, 168 },
    { "Weather", 10, 28, 53, 168 },
    { "Timer", 58, 29, 12, 168 },
    { "Activity", 8, 39, 32, 168 },
    { "Lights", 58, 41, 10, 168 },
    { "Recorder", 53, 20, 16, 168 },
    { "Calendar", 50, 52, 54, 168 },
    { "Level", 8, 35, 39, 168 },
    { "Settings", 22, 24, 27, 168 },
    { "Assistant", 19, 20, 54, 168 },
};
