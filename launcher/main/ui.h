// The launcher itself: screens, springs and gestures. Portable C, a port of the browser mockup.
#pragma once
#include "glass.h"
#include "dice.h"
#include "online.h"

typedef struct {
    int year, month, day, hour, min; // month and day from 1
    double wall_s;                   // any steadily rising seconds, for the voice animation
    int battery;                     // percent, -1 without a battery
    bool charging;
    float tilt[2];                   // 1 is 30 degrees; right side down and bottom edge down are positive
    float light[2];                  // the same, but held still while something moves
    char note[32];                   // small line at the bottom, for the speed display
} env_t;
typedef struct { uint8_t wall, wifi, bt, bell, lamps, brightness, volume; dice_set_t dice; } settings_t; // what is worth remembering. Only add at the end

extern env_t env;
extern net_t net;          // set by the network code
extern town_t place;       // the chosen town, kept over a restart by main.c
extern bool ui_fahrenheit;
bool ui_init(const void *assets, const void *dice, void *(*alloc)(size_t)); // assets.bin and dice.bin, readable for good
scene_t *ui_scene(void);
void ui_load(const settings_t *s);
settings_t ui_settings(void);
void ui_down(float x, float y, double ms);
void ui_move(float x, float y, double ms);
void ui_up(void);
void ui_home(void);
bool ui_wants_motion(void);         // the dice are out: call ui_motion every frame
bool ui_motion(float gx, float gy, float gz, float dt); // the board's own movement in g, without gravity. True while it shakes the dice
// Advance by dt seconds and return what to draw. nrects is 0 when nothing changed.
const frame_t *ui_frame(float dt, double ms);
void ui_redraw(void);
bool ui_touched(void);             // a finger is down
bool ui_busy(void);                // something is moving or a finger is down
void ui_prefetch(bool (*more)(void)); // prepare pictures the next gesture will need
extern void (*ui_net)(int cmd, const char *a, const char *b); // what the person asks of the network, see online.h
extern void (*ui_set_clock)(void); // called after env's date or time was changed on screen
