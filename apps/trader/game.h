// The rules of the trading game: worlds, prices, the ship and what happens on the way. Draws nothing.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

enum { WATER, FOOD, METAL, MEDS, CHIPS, RELICS, GOODS };
enum { VERDA, CINDER, HALE, NOVUM, OCHRE, LUMEN, GOLIATH, KNOT, WORLDS };
enum { HOLD, ENGINE, SHIELD, GUNS, PARTS };
enum { CALM, PIRATES, PATROL }; // who waits on the way
#define LEVELS 4 // of each part of the ship, the first comes with it
#define LOAN 20000
#define DAYS 60
#define START_CREDITS 1000
#define HULL 100
#define MOST 999999999

typedef struct { const char *name; uint32_t base; } good_t;
typedef struct { const char *name, *about; int16_t x, y; uint8_t r; uint32_t tint; int8_t makes[GOODS]; } world_t; // makes: 2 a lot of it, so that it is cheap, 0 usual, -2 badly needed
typedef struct { const char *name; const char *does[LEVELS]; /* not for the hold */ uint32_t cost[LEVELS]; } part_t;
typedef struct { const char *name, *about; int32_t cost; uint8_t hold[LEVELS]; uint8_t days, harm, guns, agile, girth, parts; } ship_t; // from days on all in hundredths: time for a trip, damage taken, damage done, how quickly it turns, how wide it is, what its parts cost
enum { SPARROW, DART, MULE, WARDEN, NOVA, SHIPS };
extern const ship_t SHIP[SHIPS];
extern const good_t GOOD[GOODS];
extern const world_t WORLD[WORLDS];
extern const part_t PART[PARTS];

typedef struct __attribute__((packed)) { // all that is saved. At most APP_SAVED bytes
    uint8_t mark, seed;
    int32_t credits;
    uint16_t loan, day;
    uint8_t world, hull, parts;    // parts: two bits for each
    uint8_t cargo[GOODS];
    uint16_t paid[GOODS];          // what one piece cost on average
    uint8_t push[WORLDS * GOODS / 2]; // how far trading has moved the prices, four bits each, 8 is not at all
    uint8_t flags;
    int32_t best;
    uint8_t ship;                  // new in version 2. Before, there was only the first
} save_t;
#define OLD_SAVE 60
_Static_assert(sizeof(save_t) <= 64, "too much to save");
enum { STARTED = 1, WON = 2, LOST = 4, SEEN_TRADE = 8, SEEN_FLY = 16 };
#define SAVE_MARK 0x51
extern save_t S;

typedef struct { bool on; int world, good; bool dear; const char *what; int left; } news_t; // left: days until it ends

void game_new(uint8_t seed);
bool game_load(const void *data, size_t n);
int part(int p);
int hold_size(void);
int cargo_count(void);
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
