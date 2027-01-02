// The rules of the trading game: worlds, prices, the ship and what happens on the way. Draws nothing.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

enum { WATER, FOOD, METAL, MEDS, CHIPS, RELICS, GOODS };
enum { VERDA, CINDER, HALE, NOVUM, OCHRE, LUMEN, GOLIATH, KNOT, WORLDS, PLACES }; // a starbase comes after the worlds
enum { HOLD, ENGINE, SHIELD, GUNS, PARTS };
enum { CALM, PIRATES, PATROL }; // who waits on the way
#define LEVELS 4 // of each part of the ship, the first comes with it
#define LOAN 20000
#define DAYS 60
#define START_CREDITS 1000
#define HULL 100
#define MOST 999999999

typedef struct { const char *name; uint32_t base; } good_t;
enum { DRAWN, GARDEN, LAVA, ICE, CITY, DESERT, JUNGLE, GAS, MOON, OCEAN, TEMPEST, KINDS, STATION }; // of worlds. Drawn: one of the eight at home, its picture is in trader.bin
typedef struct { char name[12]; const char *about; int16_t x, y; uint8_t r; uint32_t tint; int8_t makes[GOODS]; /* 2 a lot of it, so that it is cheap, 0 usual, -2 badly needed */ uint8_t kind, hue, air; /* air: how thick, in hundredths */ bool rings, lawless; uint32_t seed; } world_t;
typedef struct { char name[12]; const char *about; uint32_t rgb; float x, y, size; int out, danger; /* 0 to 5 */ int cheap, dear; /* goods, or -1 */ uint32_t seed; } star_t; // x, y: in steps from home. out: jumps from home
typedef struct { const char *name; const char *does[LEVELS]; /* not for the hold */ uint32_t cost[LEVELS]; } part_t;
typedef struct { const char *name, *about; int32_t cost; uint8_t hold[LEVELS]; uint8_t days, harm, guns, agile, girth, parts; } ship_t; // from days on all in hundredths: time for a trip, damage taken, damage done, how quickly it turns, how wide it is, what its parts cost
enum { SPARROW, DART, MULE, WARDEN, NOVA, SHIPS };
extern const ship_t SHIP[SHIPS];
extern const good_t GOOD[GOODS];
extern world_t WORLD[PLACES];   // the ones around this star, and then maybe a starbase
extern int worlds;              // how many worlds there are
extern int places;              // and with the starbase, if there is one
extern star_t SUN;              // and the star itself
extern const part_t PART[PARTS];

typedef struct __attribute__((packed)) { // all that is saved. At most APP_SAVED bytes
    uint8_t mark, seed;
    int32_t credits;
    uint8_t job, done;             // job: 0 or 128, then five bits of when it was offered and two of which. done: again when, and three bits of which were taken. Up to version 4 the loan was here
    uint16_t day;
    uint8_t world, hull, parts;    // parts: two bits for each
    uint8_t cargo[GOODS];
    uint16_t paid[GOODS];          // what one piece cost on average
    uint8_t push[WORLDS * GOODS / 2]; // how far trading has moved the prices, four bits each, 8 is not at all
    uint8_t flags;
    int32_t best;
    uint8_t ship;                  // new in version 2. Before, there was only the first
    int8_t sx, sy;                 // new in version 3: which star, in steps from home
    uint8_t record;                // the most jumps from home so far
} save_t;
#define OLD_SAVE 60
#define OLD_SAVE2 61
_Static_assert(sizeof(save_t) <= 64, "too much to save");
enum { STARTED = 1, WON = 2, LOST = 4, SEEN_TRADE = 8, SEEN_FLY = 16 };
#define SAVE_MARK 0x52
#define OLD_MARK 0x51
_Static_assert(sizeof(save_t) == 64, "the same place for everything as in version 4");
extern save_t S;

typedef struct { bool on; int world, good; bool dear; const char *what; int left; } news_t; // left: days until it ends

typedef struct { bool on, risky; int to, n, pay, last; const char *what; } job_t; // to carry n crates to a world until the day last
enum { DICE = 1, REELS = 2, ROCKET = 4 }; // games for money

void game_new(uint8_t seed);
bool game_load(const void *data, size_t n);
uint32_t hsv(float h, float s, float v); // h from 0 to 1, and round again
star_t star_at(int sx, int sy);
void arrive_at_star(void);            // makes the worlds around the star in S
int days_to_star(int sx, int sy);
int fuel_to_star(int sx, int sy);
bool in_reach(int sx, int sy);        // of the engine. The stars next to this one always are
int jump(int sx, int sy);             // returns what is paid for having been the first this far out
int trouble(void);                    // days and distance together make everything harder, and worth more
int loan(void);                       // what is still owed: all of it or nothing
int part(int p);
int hold_size(void);
int cargo_count(void);
int free_room(void);                  // what fits in, next to the cargo and a job's crates
int cargo_worth(int world);           // about, from what is usual there and the news
int cargo_paid(void);                 // what it cost
int price(int world, int good);       // to buy one
int price_sell(int world, int good);  // for selling one
int deal(int good, int n);            // what n pieces cost here, or bring if n is under 0
int usual(int good);
int most_to_buy(int good);
void trade(int good, int n);          // n under 0 sells
news_t news(int slot);                // 0 and 1
int days_to(int world);
int fuel_to(int world);
int auto_to(int world);               // what the autopilot takes on top
bool is_base(int w);
bool sells_part(int w, int p);        // many places have no parts, or only some
bool sells_ship(int w, int ship);
int ships_for_sale(int w);
int where_part(int p);                // the nearest place around this star that has it, or -1
int where_ships(void);
int games(int w);                     // which ones are played there
int most_to_bet(int w);
job_t job_now(void);
job_t job_offer(int slot);            // 0 to 2, at a starbase. They change every five days
bool job_take(int slot);
void job_drop(void);
int job_arrive(bool *late);           // pays if this is where the crates go. 0 if not
int swap_value(int g);                // at a starbase goods are only swapped, and that does not move what they count for
int swap_most(int give, int get);     // how many can be given, so that what comes fits in
int swap_gets(int give, int get, int n);
void swap(int give, int get, int n);
int part_cost(int p);                 // of the next level
int ship_value(void);                 // what the yard gives for the one you have, with its parts
int ship_price(int ship);             // after that. Under 0: you get money back
bool buy_ship(int ship);              // false: too expensive, or the cargo does not fit
int repair_cost(void);
void repair(void);
bool buy_part(int p);
bool pay_loan(void);
int worth(void);                      // credits and cargo, less the loan
int meets(int world);                 // who waits on the way there. Ask before travel()
void travel(int world);               // takes the fuel and the days
bool out_of_time(void);
int tribute(int who);                 // what pirates or the patrol want
int loot(void);                       // what a beaten pirate leaves
float guns(void);                     // damage done by one shot
bool hurt(int n);                     // true if the ship is done for
void wreck(void);                     // what happens then
int find_cargo(int good, int n);      // takes up to n pieces on board for nothing, returns how many
int lose_cargo(int n);                // loses up to n pieces, returns how many
