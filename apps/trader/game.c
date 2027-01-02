#include "game.h"

const good_t GOOD[GOODS] = { { "Water", 20 }, { "Food", 40 }, { "Metal", 75 }, { "Medicine", 140 }, { "Chips", 240 }, { "Relics", 420 } };
const world_t WORLD[WORLDS] = {
    //                                                            water food metal meds chips relics
    { "Verda",   "Farms and forests",  84, 246, 26, 0x6fdc8c, {  1,  2, -1,  0, -2,  0 } },
    { "Cinder",  "Lava mines",        302, 318, 23, 0xff7a45, { -2, -1,  2, -1,  0,  0 } },
    { "Hale",    "Ice fields",        190, 98, 23, 0x9fdcff, {  2, -2,  0,  1,  0, -1 } },
    { "Novum",   "One great city",    192, 216, 26, 0x7fb0ff, { -1, -1, -2,  0,  2, -2 } },
    { "Ochre",   "Desert traders",     64, 130, 24, 0xf0b060, { -2,  0,  1, -2, -1,  1 } },
    { "Lumen",   "Glowing jungle",    194, 344, 23, 0xff8fd0, {  0,  1, -1,  2, -1,  0 } },
    { "Goliath", "Gas giant station", 298, 172, 26, 0xffcf8a, { -1, -2, -2, -2,  1, -2 } },
    { "The Knot", "No questions asked", 68, 362, 18, 0xc9a2ff, { 0, -1,  0, -2, -2,  2 } },
};
const part_t PART[PARTS] = {
    { "Hold",   { 0 }, { 0, 1500, 5000, 14000 } },
    { "Engine", { "Slow", "Quick", "Fast", "Blazing" }, { 0, 2000, 6000, 15000 } },
    { "Shield", { "Thin", "Good", "Strong", "Mighty" }, { 0, 1200, 3500, 9000 } },
    { "Guns",   { "Light", "Twin", "Heavy", "Fierce" }, { 0, 1000, 3000, 8000 } },
};
const ship_t SHIP[SHIPS] = {
    { "Sparrow", "Small and honest",     2000, { 20, 35, 55, 80 },   100, 100, 100, 100, 100, 100 },
    { "Dart",    "Fast and nimble",      6000, { 15, 26, 40, 60 },    65, 110, 110, 160,  78, 110 },
    { "Mule",    "Room for everything",  7500, { 45, 70, 105, 150 }, 125,  80,  80,  70, 122, 150 },
    { "Warden",  "Built to fight",      18000, { 32, 50, 75, 110 },   90,  52, 190, 115, 105, 170 },
    { "Nova",    "The best there is",   60000, { 65, 100, 145, 200 }, 55,  50, 180, 145, 108, 250 },
};
save_t S;

static uint32_t hash(uint32_t a, uint32_t b, uint32_t c)
{
    uint32_t h = S.seed * 0x9E3779B1u ^ a * 0x85EBCA77u ^ b * 0xC2B2AE3Du ^ (c + 1) * 0x27D4EB2Fu;
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; return h ^ h >> 15;
}
static float unit(uint32_t h) { return (h >> 8) / 16777216.f; }
static int push(int w, int g) { const int i = w * GOODS + g; return (S.push[i / 2] >> (i & 1) * 4 & 15) - 8; }
static void set_push(int w, int g, int v)
{
    const int i = w * GOODS + g, s = (i & 1) * 4;
    v = v < -8 ? -8 : v > 7 ? 7 : v;
    S.push[i / 2] = (S.push[i / 2] & ~(15 << s)) | (v + 8) << s;
}

void game_new(uint8_t seed)
{
    const int32_t best = S.best;
    const uint8_t seen = S.flags & (SEEN_TRADE | SEEN_FLY);
    memset(&S, 0, sizeof S);
    S.mark = SAVE_MARK; S.seed = seed; S.best = best; S.flags = STARTED | seen;
    S.credits = START_CREDITS; S.loan = LOAN; S.hull = HULL; S.world = VERDA;
    memset(S.push, 0x88, sizeof S.push);
}
bool game_load(const void *data, size_t n)
{
    save_t s;
    if (n != sizeof s && n != OLD_SAVE) return false;
    memset(&s, 0, sizeof s);
    memcpy(&s, data, n);
    if (s.mark != SAVE_MARK || s.world >= WORLDS || s.hull > HULL || s.credits < 0 || s.credits > MOST || s.best < 0 || s.ship >= SHIPS) return false;
    S = s;
    if (cargo_count() > hold_size()) { memset(&S, 0, sizeof S); return false; }
    return true;
}

int part(int p) { return S.parts >> p * 2 & 3; }
int hold_size(void) { return SHIP[S.ship].hold[part(HOLD)]; }
int cargo_count(void) { int n = 0; for (int i = 0; i < GOODS; i++) n += S.cargo[i]; return n; }
int usual(int g) { return GOOD[g].base; }

/* ---------- prices: made from the seed and the day, so nothing of them has to be saved ---------- */
#define TERM 7 // days that one piece of news lasts
static const struct { int8_t good; bool dear; const char *what; } STORY[] = {
    { WATER, true, "Drought" }, { FOOD, true, "Bad harvest" }, { METAL, true, "Building boom" }, { MEDS, true, "Fever outbreak" }, { CHIPS, true, "Robot craze" }, { RELICS, true, "Museum opening" },
    { WATER, false, "Ice comet landed" }, { FOOD, false, "Record harvest" }, { METAL, false, "New mine" }, { MEDS, false, "New laboratory" }, { CHIPS, false, "Factory surplus" }, { RELICS, false, "Ruins found" },
};
static news_t news_on(int slot, int day)
{
    const int t = day + slot * (TERM / 2 + 1), term = t / TERM;
    const uint32_t h = hash(1000 + slot, term, 0);
    const int k = h % 12, w = (h >> 8) % WORLDS;
    news_t n = { term > 0 || slot, w, STORY[k].good, STORY[k].dear, STORY[k].what, TERM - t % TERM };
    const int m = WORLD[w].makes[n.good];
    if (n.dear ? m > 0 : m < 0) n.world = (w + 3) % WORLDS; // no drought on the ice world, mostly
    return n;
}
news_t news(int slot) { return news_on(slot, S.day); }
static float told(int w, int g, int day)
{
    float f = 1;
    for (int i = 0; i < 2; i++) { const news_t n = news_on(i, day); if (n.on && n.world == w && n.good == g) f *= n.dear ? 1.5f : .68f; }
    return f;
}
static float there(int w, int g) // what it costs there, against what is usual everywhere
{
    static const float F[5] = { 1.32f, 1.15f, 1, .87f, .76f };
    return F[WORLD[w].makes[g] + 2];
}
static float level(int w, int g) // without what trading did
{
    const int a = S.day / 4;
    const float t = (S.day % 4) / 4.f, u = unit(hash(w, g, a)), v = unit(hash(w, g, a + 1));
    return there(w, g) * (.84f + .32f * (u + (v - u) * t)) * told(w, g, S.day);
}
#define STEP .03f      // of the price, for one step of push
#define PIECES 6       // move it by one step
static int one(int g, float l, float p, bool sell) { p = p < -8 ? -8 : p > 7 ? 7 : p; const int v = (int)(GOOD[g].base * l * (1 + STEP * p) * (sell ? .9375f : 1) + .5f); return v < 1 ? 1 : v; }
int price(int w, int g) { return one(g, level(w, g), push(w, g), false); }
int price_sell(int w, int g) { return one(g, level(w, g), push(w, g), true); }
int deal(int g, int n) // every piece moves the price a little, so buying and selling back never pays
{
    const float l = level(S.world, g), p = push(S.world, g), d = n < 0 ? -1 : 1;
    int sum = 0;
    for (int i = 0; i < n * d; i++) sum += one(g, l, p + d * (i + .5f) / PIECES, n < 0);
    return sum;
}
int cargo_worth(int w)
{
    float sum = 0;
    for (int i = 0; i < GOODS; i++) sum += S.cargo[i] * GOOD[i].base * there(w, i) * told(w, i, S.day);
    return (int)(sum * 15 / 16);
}
int cargo_paid(void) { int sum = 0; for (int i = 0; i < GOODS; i++) sum += S.cargo[i] * S.paid[i]; return sum; }
int most_to_buy(int g)
{
    const int room = hold_size() - cargo_count();
    int n = S.credits / price(S.world, g);
    if (n > room) n = room;
    while (n && deal(g, n) > S.credits) n--;
    return n;
}
void trade(int g, int n)
{
    if (n > most_to_buy(g)) n = most_to_buy(g);
    if (n < -S.cargo[g]) n = -S.cargo[g];
    if (!n) return;
    if (n > 0) {
        const int all = deal(g, n);
        S.paid[g] = (S.paid[g] * S.cargo[g] + all + (S.cargo[g] + n) / 2) / (S.cargo[g] + n);
        S.credits -= all;
    } else S.credits += deal(g, n);
    if (S.credits > MOST) S.credits = MOST;
    S.cargo[g] += n;
    set_push(S.world, g, push(S.world, g) + (n > 0 ? (n + 3) / PIECES : -((-n + 3) / PIECES)));
}

/* ---------- the ship ---------- */
int part_cost(int p) { const int l = part(p) + 1; return l < LEVELS ? PART[p].cost[l] * SHIP[S.ship].parts / 100 : 0; }
int ship_value(void)
{
    int all = SHIP[S.ship].cost;
    for (int p = 0; p < PARTS; p++) for (int l = 1; l <= part(p); l++) all += PART[p].cost[l] * SHIP[S.ship].parts / 100;
    return all / 2;
}
int ship_price(int k) { return SHIP[k].cost - ship_value(); }
bool buy_ship(int k)
{
    if (k == S.ship || ship_price(k) > S.credits || cargo_count() > SHIP[k].hold[0]) return false;
    S.credits -= ship_price(k);
    S.ship = k; S.parts = 0; S.hull = HULL;
    return true;
}
int repair_cost(void) { return (HULL - S.hull) * (4 + 3 * part(SHIELD)); }
void repair(void)
{
    const int c = repair_cost();
    if (c <= S.credits) { S.credits -= c; S.hull = HULL; return; }
    const int one = 4 + 3 * part(SHIELD), n = S.credits / one;
    S.credits -= n * one; S.hull += n;
}
bool buy_part(int p)
{
    const int l = part(p) + 1;
    if (l >= LEVELS || S.credits < part_cost(p)) return false;
    S.credits -= part_cost(p);
    S.parts += 1 << p * 2;
    return true;
}
bool pay_loan(void)
{
    if (!S.loan || S.credits < S.loan) return false;
    S.credits -= S.loan; S.loan = 0; S.flags |= WON;
    return true;
}
int worth(void)
{
    int sum = S.credits - S.loan + ship_value();
    for (int i = 0; i < GOODS; i++) sum += S.cargo[i] * usual(i);
    return sum;
}

/* ---------- on the way ---------- */
static int far(int w) // in hundredths of a day with the first engine
{
    const int dx = WORLD[w].x - WORLD[S.world].x, dy = WORLD[w].y - WORLD[S.world].y;
    int q = dx * dx + dy * dy, r = 0;
    while ((r + 1) * (r + 1) <= q) r++;
    return r * 100 / 90;
}
int days_to(int w)
{
    static const uint8_t V[LEVELS] = { 100, 75, 55, 40 };
    const int d = (far(w) * V[part(ENGINE)] * SHIP[S.ship].days / 100 + 5000) / 10000;
    return d < 1 ? 1 : d;
}
int fuel_to(int w) { const int f = 10 + far(w) / 8; return f < S.credits ? f : S.credits; } // never so much that a poor trader is stuck
int auto_to(int w) { return 30 + far(w) / 4 + cargo_count() * 2; }
int meets(int w)
{
    const uint32_t h = hash(2000 + S.world, w, S.day);
    const float u = unit(h), v = unit(hash(3000, w, S.day));
    if (S.day < 3) return CALM; // the first trips are quiet
    if (S.cargo[RELICS] && v < .3f && w != KNOT) return PATROL;
    int load = 0;
    for (int i = 0; i < GOODS; i++) load += S.cargo[i] * usual(i);
    return u < .12f + (load > 3000 ? .08f : 0) + (load > 15000 ? .06f : 0) + (w == KNOT || S.world == KNOT ? .1f : 0) ? PIRATES : CALM;
}
void travel(int w)
{
    const int d = days_to(w);
    S.credits -= fuel_to(w);
    S.day += d;
    S.world = w;
    for (int i = 0; i < WORLDS; i++) for (int g = 0; g < GOODS; g++) { // prices settle again, one step a day
        const int p = push(i, g);
        set_push(i, g, p > 0 ? (p > d ? p - d : 0) : p < -d ? p + d : 0);
    }
}
bool out_of_time(void) { return S.loan && S.day > DAYS; }
int tribute(int who)
{
    int load = 0;
    for (int i = 0; i < GOODS; i++) load += S.cargo[i] * usual(i);
    if (who == PATROL) return S.cargo[RELICS] * usual(RELICS) / 4;
    return 60 + load / 8 + S.credits / 20;
}
int loot(void) { return 150 + S.day * 12 + hash(4000, S.day, S.world) % 200; }
float guns(void) { static const float V[LEVELS] = { .042f, .062f, .09f, .13f }; return V[part(GUNS)] * SHIP[S.ship].guns / 100; }
int find_cargo(int g, int n)
{
    const int room = hold_size() - cargo_count();
    if (n > room) n = room;
    if (n > 0) { S.paid[g] = S.paid[g] * S.cargo[g] / (S.cargo[g] + n); S.cargo[g] += n; }
    return n;
}
bool hurt(int n)
{
    static const uint8_t V[LEVELS] = { 100, 70, 50, 34 };
    n = (n * V[part(SHIELD)] * SHIP[S.ship].harm / 100 + 50) / 100;
    S.hull = S.hull > n ? S.hull - n : 0;
    return !S.hull;
}
void wreck(void)
{
    memset(S.cargo, 0, sizeof S.cargo);
    memset(S.paid, 0, sizeof S.paid);
    S.credits -= S.credits / 4;
    S.day += 2;
    S.hull = 30;
}
int lose_cargo(int n)
{
    int lost = 0;
    for (int g = GOODS - 1; g >= 0 && n; g--) { const int k = S.cargo[g] < n ? S.cargo[g] : n; S.cargo[g] -= k; n -= k; lost += k; }
    return lost;
}
