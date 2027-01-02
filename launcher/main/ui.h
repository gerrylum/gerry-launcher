// The launcher itself: screens, springs and gestures. Portable C, a port of the browser mockup.
#pragma once
#include "glass.h"
#include "online.h"
#include "shelf.h"
#include "talk.h"
#include "tape.h"
#include "assets.h"

typedef struct {
    int year, month, day, hour, min; // month and day from 1
    double wall_s;                   // any steadily rising seconds, for the voice animation
    int battery;                     // percent, -1 without a battery
    bool charging;
    float tilt[2];                   // 1 is 30 degrees; right side down and bottom edge down are positive
    float light[2];                  // the same, but held still while something moves
    char note[32];                   // small line at the top, for the speed display
    int version;                     // of the launcher: the build number
    char name[VERSION_NAME];         // and what people see
    bool usb, speed;                 // plugged in; the speed display is on
    int card_free;                   // MB on the memory card, -1 if not known
    int sec;                         // of the clock
} env_t;
typedef struct { uint8_t wall, wifi, bt, bell, old_lamps, brightness, volume; uint8_t old_dice[6];
    uint8_t dim, off, off_usb, raise, twelve, zone, look, timer[3]; } settings_t; // what is worth remembering. Only add at the end. bt, old_lamps: no longer used. old_dice: from when the dice were part of the launcher
#define MAX_KNOWN 32
typedef struct { struct { char id[13]; uint8_t hidden; } app[MAX_KNOWN]; } order_t; // the apps in the order of the sheet, also those of a card that is not in. The launcher's own are "#1", "#2", "#5", "#8" and "#9"

enum { APP_WEATHER = IMG_APP_WEATHER / 20, APP_TIMER = IMG_APP_TIMER / 20, APP_RECORDER = IMG_APP_VOICE / 20, APP_SETTINGS = IMG_APP_SETTINGS / 20, APP_ASSISTANT = IMG_APP_ASSISTANT / 20 }; // the launcher's own apps, in the order of APP. Those of the card follow from APPS on

extern env_t env;
extern net_t net;          // set by the network code
extern town_t place;       // the chosen town, kept over a restart by main.c
extern bool ui_fahrenheit;
extern talk_t talk;         // set by the assistant's code
extern char ui_server[TALK_SERVER]; // the address of its server, kept over a restart by main.c
extern bool ui_anywhere;    // the server also gave an address that works away from home
extern void (*ui_talk)(int what); // what the person wants of it, see talk.h
extern rec_t rec;           // set by the recorder's code, as is the next one
extern tapes_t tapes;
extern void (*ui_tape)(const tape_order_t *o); // what the person wants of it, see tape.h
void ui_wish(const wish_t *w, char *how, size_t n); // does what the assistant was asked to do with the timers, and says how it went
bool ui_talking(void);             // it listens, thinks or speaks: the screen stays on
bool ui_init(const void *assets, const void *letters, void *(*alloc)(size_t)); // assets.bin and keys.bin, readable for good
scene_t *ui_scene(void);
void ui_load(const settings_t *s);
settings_t ui_settings(void);
int ui_dim_after(void);            // seconds without touch, 0 is never
int ui_off_after(bool usb);
order_t *ui_order(void);           // main.c stores it and fills it in at the start
extern void (*ui_system)(int what);
enum { SYS_RESTART, SYS_ERASE, SYS_SPEED }; // start again; the same with nothing remembered; speed display on or off
extern void (*ui_clear)(const char *id); // forget what this app stored
void ui_down(float x, float y, double ms);
void ui_move(float x, float y, double ms);
void ui_up(void);
void ui_home(void);
bool ui_wants_motion(void);         // an app follows the board: call ui_motion every frame
bool ui_motion(float gx, float gy, float gz, float dt); // the board's own movement in g, without gravity. True while it does something
// Advance by dt seconds and return what to draw. nrects is 0 when nothing changed.
const frame_t *ui_frame(float dt, double ms);
bool ui_ringing(double ms);          // a timer ran out and its alarm sounds. Also has to be asked while the screen is off
int ui_chime(void);                  // since the last call: 1 for another round of the alarm, -1 to silence it, 0 for nothing
void ui_redraw(void);
bool ui_touched(void);             // a finger is down
bool ui_busy(void);                // something is moving or a finger is down
bool ui_rolling(void);             // a long name rolls through its place. Needs every frame, but otherwise all is at rest
void ui_prefetch(bool (*more)(void)); // prepare pictures the next gesture will need
extern void (*ui_net)(int cmd, const char *a, const char *b); // what the person asks of the network, see online.h
extern void (*ui_set_clock)(void); // called after env's date or time was changed on screen

// Apps on the memory card. One at a time is in memory.
bool ui_card_idle(void);                    // no app of the card is on the screen, so ui_shelf may be called
void ui_shelf(const shelf_t *s);            // the apps on the card changed. Whatever belonged to the old ones may be freed afterwards
extern void (*ui_load_app)(int i);          // app i of the shelf is wanted. Whatever belonged to the last one may be freed. Answered by:
void ui_app_loaded(int i, app_main_t start, const char *why, const void *saved, size_t n); // start 0: it did not work, why says so
extern void *(*ui_app_alloc)(size_t n);     // memory for it, freed with it
extern void (*ui_card_look)(void);          // look at the card again
bool ui_app_saved(char id[16], void *data, size_t *n); // true once when an app has something to store
int ui_knocks(knock_t *o, int most);        // the sounds since the last call
bool ui_sound_soon(void);                   // true once when sound is about to come
