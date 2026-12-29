// Written by tools/assets.js. App icons come in 20 sizes each, 40 to 78 px in steps of 2.
#pragma once
enum { IMG_APP_MUSIC = 0, IMG_APP_WEATHER = 20, IMG_APP_TIMER = 40, IMG_APP_ACTIVITY = 60, IMG_APP_LIGHTS = 80, IMG_APP_VOICE = 100, IMG_APP_CALENDAR = 120, IMG_APP_LEVEL = 140, IMG_APP_SETTINGS = 160, IMG_WIFI_W = 180, IMG_WIFI_K = 181, IMG_BT_W = 182, IMG_BT_K = 183, IMG_BELL_W = 184, IMG_BELL_K = 185, IMG_SUN = 186, IMG_VOL = 187, IMG_ART_80 = 188, IMG_ART_144 = 189, IMG_PREV = 190, IMG_NEXT = 191, IMG_PLAY = 192, IMG_PAUSE = 193, IMG_LAMP_W = 194, IMG_LAMP_K = 195, IMG_THUMB = 196, IMG_SKY_SUN = 199, IMG_SKY_SUN_96 = 200, IMG_SKY_MOON = 201, IMG_SKY_MOON_96 = 202, IMG_SKY_SUNB = 203, IMG_SKY_SUNB_96 = 204, IMG_SKY_MOONB = 205, IMG_SKY_MOONB_96 = 206, IMG_SKY_CLOUD = 207, IMG_SKY_CLOUD_96 = 208, IMG_SKY_RAIN = 209, IMG_SKY_RAIN_96 = 210, IMG_SKY_SNOW = 211, IMG_SKY_SNOW_96 = 212, IMG_SKY_BOLT = 213, IMG_SKY_BOLT_96 = 214, IMG_SKY_FOG = 215, IMG_SKY_FOG_96 = 216, IMG_COUNT = 217 };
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
#define APPS 9
static const struct { const char *name; uint8_t r, g, b, a; } APP[APPS] = {
    { "Music", 50, 12, 23, 168 },
    { "Weather", 10, 28, 53, 168 },
    { "Timer", 58, 29, 12, 168 },
    { "Activity", 8, 39, 32, 168 },
    { "Lights", 58, 41, 10, 168 },
    { "Voice", 53, 20, 16, 168 },
    { "Calendar", 50, 52, 54, 168 },
    { "Level", 8, 35, 39, 168 },
    { "Settings", 22, 24, 27, 168 },
};
