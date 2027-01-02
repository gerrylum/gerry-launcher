#include "game.h"
#include <math.h>

const good_t GOOD[GOODS] = { { "Water", 20 }, { "Food", 40 }, { "Metal", 75 }, { "Medicine", 140 }, { "Chips", 240 }, { "Relics", 420 } };
static const world_t HOME[WORLDS] = {
    //                                                            water food metal meds chips relics
    { "Verda",   "Farms and forests",  84, 246, 26, 0x6fdc8c, {  1,  2, -1,  0, -2,  0 }, DRAWN, 0, 18, false, false },
    { "Cinder",  "Lava mines",        302, 318, 23, 0xff7a45, { -2, -1,  2, -1,  0,  0 }, DRAWN, 0, 18, false, false },
    { "Hale",    "Ice fields",        190, 98, 23, 0x9fdcff, {  2, -2,  0,  1,  0, -1 }, DRAWN, 0, 18, false, false },
    { "Novum",   "One great city",    192, 216, 26, 0x7fb0ff, { -1, -1, -2,  0,  2, -2 }, DRAWN, 0, 26, false, false },
    { "Ochre",   "Desert traders",     64, 130, 24, 0xf0b060, { -2,  0,  1, -2, -1,  1 }, DRAWN, 0, 18, false, false },
    { "Lumen",   "Glowing jungle",    194, 344, 23, 0xff8fd0, {  0,  1, -1,  2, -1,  0 }, DRAWN, 0, 26, false, false },
    { "Goliath", "Gas giant station", 298, 172, 26, 0xffcf8a, { -1, -2, -2, -2,  1, -2 }, DRAWN, 0, 18, true, false },
    { "The Knot", "No questions asked", 68, 362, 18, 0xc9a2ff, { 0, -1,  0, -2, -2,  2 }, DRAWN, 0, 0, false, true },
};
world_t WORLD[PLACES];
int worlds, places;
star_t SUN;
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
    uint32_t h = (S.seed | (uint8_t)S.sx << 8 | (uint8_t)S.sy << 16) * 0x9E3779B1u ^ a * 0x85EBCA77u ^ b * 0xC2B2AE3Du ^ (c + 1) * 0x27D4EB2Fu;
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; return h ^ h >> 15;
}
static float unit(uint32_t h) { return (h >> 8) / 16777216.f; }
static int push(int w, int g) { if (w >= WORLDS) return 0; const int i = w * GOODS + g; return (S.push[i / 2] >> (i & 1) * 4 & 15) - 8; }
static void set_push(int w, int g, int v)
{
    if (w >= WORLDS) return;
    const int i = w * GOODS + g, s = (i & 1) * 4;
    v = v < -8 ? -8 : v > 7 ? 7 : v;
    S.push[i / 2] = (S.push[i / 2] & ~(15 << s)) | (v + 8) << s;
}


/* ---------- the stars: nothing of them is kept, everything comes from the seed and the place ---------- */
uint32_t hsv(float h, float s, float v)
{
    h = (h - floorf(h)) * 6;
    const int i = (int)h; const float f = h - i, p = v * (1 - s), q = v * (1 - s * f), t = v * (1 - s * (1 - f));
    const float c[6][3] = { { v, t, p }, { q, v, p }, { p, v, t }, { p, q, v }, { t, p, v }, { v, p, q } }, *k = c[i % 6];
    return (uint32_t)(k[0] * 255) << 16 | (uint32_t)(k[1] * 255) << 8 | (uint32_t)(k[2] * 255);
}
static uint32_t dice;
static int roll(int n) { dice = dice * 1664525 + 1013904223; return (int)((dice >> 9) % n); }
static void name_it(char *s)
{
    static const char A[][5] = { "Ka", "Ve", "Or", "Zan", "Tal", "Mi", "Xe", "Bel", "Dra", "Eri", "Fen", "Gal", "Hy", "Iso", "Jun", "Kry", "Lu", "Mor", "Ne", "Os", "Pra", "Qua", "Rho", "Sel", "Thal", "Ul", "Vor", "Wyn", "Ys", "Zeph", "Ar", "Cor" };
    static const char B[][5] = { "dor", "ra", "ris", "th", "mar", "lon", "vek", "tia", "rus", "no", "lix", "gard", "ria", "ton", "pha", "zar", "mis", "des", "une", "kai", "bex", "dara", "vos", "lune" };
    strcpy(s, A[roll(32)]); strcat(s, B[roll(24)]);
}
star_t star_at(int sx, int sy)
{
    static const struct { const char *s; uint32_t rgb; float size; } T[] = { { "Yellow sun", 0xffe08a, 1 }, { "Orange sun", 0xffb060, 1.05f }, { "Red dwarf", 0xff6a4a, .75f }, { "Blue giant", 0x86b4ff, 1.5f }, { "White sun", 0xf0f4ff, 1.1f }, { "Red giant", 0xff7a50, 1.6f }, { "White dwarf", 0xd8e8ff, .6f }, { "Violet star", 0xc090ff, 1 }, { "Green star", 0x80f0b0, 1 } };
    star_t s = { "Home", "Yellow sun", 0xffe08a, 0, 0, 1, 0, 0, -1, -1, 0 };
    if (!sx && !sy) return s;
    uint32_t h = (S.seed + 1) * 0x9E3779B1u ^ (uint32_t)(sx + 1000) * 0x85EBCA77u ^ (uint32_t)(sy + 1000) * 0xC2B2AE3Du;
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
    dice = s.seed = h; roll(2);
    name_it(s.name);
    const int t = roll(9); s.about = T[t].s; s.rgb = T[t].rgb; s.size = T[t].size;
    s.x = sx + (roll(61) - 30) / 100.f; s.y = sy + (roll(61) - 30) / 100.f;
    const int ax = sx < 0 ? -sx : sx, ay = sy < 0 ? -sy : sy;
    s.out = ax > ay ? ax : ay;
    s.danger = 1 + s.out / 3 + roll(2); if (s.danger > 5) s.danger = 5;
    s.cheap = roll(GOODS); do s.dear = roll(GOODS); while (s.dear == s.cheap);
    return s;
}
static void base_at(int x, int y, uint32_t seed)
{
    static const char *const N[] = { "Anchor", "Halfway", "Gateway", "Lantern", "Topside", "Freeport", "Ringside", "Crossway" }, *const A[] = { "Dock in the dark", "The last good coffee", "Everyone stops here", "Turning since forever" };
    world_t *w = &WORLD[worlds];
    *w = (world_t){ .about = A[seed >> 4 & 3], .x = x, .y = y, .r = 18, .kind = STATION, .seed = seed };
    strcpy(w->name, S.sx || S.sy ? N[seed >> 8 & 7] : "Hub");
    w->tint = S.sx || S.sy ? hsv((seed >> 12 & 255) / 256.f, .45f, 1) : 0xffc060;
    places = worlds + 1;
}
static void worlds_at_star(void);
void arrive_at_star(void) { memset(WORLD, 0, sizeof WORLD); worlds_at_star(); }
static void worlds_at_star(void)
{
    SUN = star_at(S.sx, S.sy);
    if (!S.sx && !S.sy) { memcpy(WORLD, HOME, sizeof HOME); worlds = WORLDS; base_at(130, 164, 0x1234567); return; }
    static const struct { const char *about[3]; int8_t makes[GOODS]; uint8_t hue, wide, air; } K[KINDS] = { // hue: in 256 parts, and how far it may be off
        [GARDEN] = { { "Green hills", "Wide farmland", "Quiet forests" }, { 1, 2, -1, 0, -2, 0 }, 64, 40, 18 },
        [LAVA] = { { "Rivers of fire", "Smelters and ash", "Burning ground" }, { -2, -1, 2, -1, 0, 0 }, 4, 24, 18 },
        [ICE] = { { "Frozen seas", "Endless winter", "Glacier mines" }, { 2, -2, 0, 1, 0, -1 }, 140, 30, 18 },
        [CITY] = { { "Towers everywhere", "Busy harbors", "A billion lights" }, { -1, -1, -2, 0, 2, -2 }, 154, 50, 26 },
        [DESERT] = { { "Dunes and bazaars", "Buried cities", "Salt flats" }, { -2, 0, 1, -2, -1, 1 }, 18, 20, 18 },
        [JUNGLE] = { { "Glowing forests", "Giant mushrooms", "Singing vines" }, { 0, 1, -1, 2, -1, 0 }, 218, 60, 26 },
        [GAS] = { { "Floating refinery", "Stations in the clouds", "Gas harvesters" }, { -1, -2, -2, -2, 1, -2 }, 24, 128, 18 },
        [MOON] = { { "No questions asked", "Smugglers' den", "Old mining camp" }, { 0, -1, 0, -2, -2, 2 }, 190, 128, 0 },
        [OCEAN] = { { "One deep ocean", "Fishing fleets", "Cities on stilts" }, { 2, 1, -2, -1, -1, 0 }, 90, 60, 26 },
        [TEMPEST] = { { "Storms that never end", "Thunder harvesters", "Poison clouds" }, { -1, -1, 1, 1, -2, -1 }, 44, 128, 26 },
    };
    uint8_t slot[WORLDS], kind[KINDS];
    for (int i = 0; i < WORLDS; i++) slot[i] = i;
    for (int i = 0; i < KINDS; i++) kind[i] = i;
    dice = SUN.seed ^ 0x5bd1e995; roll(2);
    for (int i = WORLDS - 1; i > 0; i--) { const int j = roll(i + 1); const uint8_t t = slot[i]; slot[i] = slot[j]; slot[j] = t; }
    for (int i = KINDS - 1; i > 1; i--) { const int j = 1 + roll(i); const uint8_t t = kind[i]; kind[i] = kind[j]; kind[j] = t; } // never two of a kind
    worlds = 5 + roll(4);
    const bool left = roll(2), up = roll(2);
    for (int i = 0; i < worlds; i++) {
        world_t *w = &WORLD[i]; const world_t *at = &HOME[slot[i]];
        *w = (world_t){ .kind = kind[i + 1] };
        bool again;
        do { name_it(w->name); again = !strcmp(w->name, SUN.name); for (int j = 0; j < i; j++) again |= !strcmp(w->name, WORLD[j].name); } while (again);
        w->about = K[w->kind].about[roll(3)];
        w->x = (left ? 368 - at->x : at->x) + roll(17) - 8; w->y = (up ? 452 - at->y : at->y) + roll(13) - 6; w->r = 18 + roll(9);
        const int wide = roll(4) ? K[w->kind].wide : 128; // now and then quite another colour
        w->hue = K[w->kind].hue + (roll(wide * 2 + 1) - wide); w->air = K[w->kind].air;
        w->rings = w->kind == GAS ? roll(3) > 0 : roll(9) == 0; w->lawless = w->kind == MOON;
        w->tint = hsv(w->hue / 256.f, .5f, 1);
        w->seed = (dice << 3) ^ (uint32_t)i * 7919 ^ SUN.seed;
        for (int g = 0; g < GOODS; g++) { int m = K[w->kind].makes[g] + (g == SUN.cheap) - (g == SUN.dear); w->makes[g] = m > 2 ? 2 : m < -2 ? -2 : m; }
    }
    places = worlds;
    if (worlds < WORLDS && roll(5) < 3) { const world_t *at = &HOME[slot[worlds]]; base_at(left ? 368 - at->x : at->x, up ? 452 - at->y : at->y, dice); }
}
static float steps_to(int sx, int sy) { const star_t s = star_at(sx, sy); return hypotf(s.x - SUN.x, s.y - SUN.y); }
bool in_reach(int sx, int sy)
{
    static const float R[LEVELS] = { 1.5f, 2, 2.5f, 3.2f };
    const int dx = sx - S.sx, dy = sy - S.sy;
    if ((!dx && !dy) || sx < -120 || sx > 120 || sy < -120 || sy > 120) return false;
    return (dx * dx <= 1 && dy * dy <= 1) || steps_to(sx, sy) <= R[part(ENGINE)];
}
int days_to_star(int sx, int sy)
{
    static const uint8_t V[LEVELS] = { 100, 75, 55, 40 };
    const int d = (int)(steps_to(sx, sy) * 2.4f * V[part(ENGINE)] * SHIP[S.ship].days / 10000 + .5f);
    return d < 1 ? 1 : d;
}
int fuel_to_star(int sx, int sy) { const int f = 60 + (int)(steps_to(sx, sy) * 90); return f < S.credits ? f : S.credits; }
int jump(int sx, int sy)
{
    S.credits -= fuel_to_star(sx, sy);
    S.day += days_to_star(sx, sy);
    S.sx = sx; S.sy = sy; S.job = S.done = 0;
    memset(S.push, 0x88, sizeof S.push);
    arrive_at_star();
    S.world = hash(5000, S.day, 0) % worlds;
    if (SUN.out <= S.record) return 0;
    S.record = SUN.out;
    const int prize = 250 * SUN.out;
    S.credits += prize;
    return prize;
}
int trouble(void) { return (S.day < 60 ? S.day : 60) + SUN.out * 5; }

void game_new(uint8_t seed)
{
    const int32_t best = S.best;
    const uint8_t seen = S.flags & (SEEN_TRADE | SEEN_FLY);
    memset(&S, 0, sizeof S);
    S.mark = SAVE_MARK; S.seed = seed; S.best = best; S.flags = STARTED | seen;
    S.credits = START_CREDITS; S.hull = HULL; S.world = VERDA;
    memset(S.push, 0x88, sizeof S.push);
    arrive_at_star();
}
static bool load(const void *data, size_t n)
{
    save_t s;
    if (n != sizeof s && n != OLD_SAVE && n != OLD_SAVE2) return false;
    memset(&s, 0, sizeof s);
    memcpy(&s, data, n);
    if (s.mark == OLD_MARK && n <= sizeof s) { if (!s.job && !s.done) s.flags |= WON; s.job = s.done = 0; s.mark = SAVE_MARK; } // the loan was there
    if (s.mark != SAVE_MARK || s.world >= PLACES || s.hull > HULL || s.credits < 0 || s.credits > MOST || s.best < 0 || s.ship >= SHIPS) return false;
    S = s;
    arrive_at_star();
    if (job_now().on && free_room() < 0) S.job = 0;
    return S.world < places && cargo_count() <= hold_size();
}
bool game_load(const void *data, size_t n)
{
    if (load(data, n)) return true;
    memset(&S, 0, sizeof S);
    arrive_at_star();
    return false;
}

int part(int p) { return S.parts >> p * 2 & 3; }
int hold_size(void) { return SHIP[S.ship].hold[part(HOLD)]; }
int cargo_count(void) { int n = 0; for (int i = 0; i < GOODS; i++) n += S.cargo[i]; return n; }
int usual(int g) { return GOOD[g].base; }
int loan(void) { return S.flags & WON ? 0 : LOAN; }
int free_room(void) { return hold_size() - cargo_count() - job_now().n; }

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
    const int k = h % 12, w = (h >> 8) % worlds;
    news_t n = { term > 0 || slot, w, STORY[k].good, STORY[k].dear, STORY[k].what, TERM - t % TERM };
    const int m = WORLD[w].makes[n.good];
    if (n.dear ? m > 0 : m < 0) n.world = (w + 3) % worlds; // no drought on the ice world, mostly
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
    const float f = F[WORLD[w].makes[g] + 2], far = SUN.out < 8 ? SUN.out : 8;
    return (1 + (f - 1) * (1 + .1f * far)) * (g == SUN.cheap ? .85f : g == SUN.dear ? 1.25f : 1); // far from home, the differences are larger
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
    if (is_base(w)) return 0;
    for (int i = 0; i < GOODS; i++) sum += S.cargo[i] * GOOD[i].base * there(w, i) * told(w, i, S.day);
    return (int)(sum * 15 / 16);
}
int cargo_paid(void) { int sum = 0; for (int i = 0; i < GOODS; i++) sum += S.cargo[i] * S.paid[i]; return sum; }
int most_to_buy(int g)
{
    const int room = free_room();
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
    if (k == S.ship || ship_price(k) > S.credits || !sells_ship(S.world, k) || cargo_count() + job_now().n > SHIP[k].hold[0]) return false;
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
    if (l >= LEVELS || S.credits < part_cost(p) || !sells_part(S.world, p)) return false;
    S.credits -= part_cost(p);
    S.parts += 1 << p * 2;
    return true;
}
bool pay_loan(void)
{
    if (!loan() || S.credits < loan()) return false;
    S.credits -= loan(); S.flags |= WON;
    return true;
}
int worth(void)
{
    int sum = S.credits - loan() + ship_value();
    for (int i = 0; i < GOODS; i++) sum += S.cargo[i] * usual(i);
    return sum;
}

/* ---------- on the way ---------- */
static int between(int a, int w) // in hundredths of a day with the first engine
{
    const int dx = WORLD[w].x - WORLD[a].x, dy = WORLD[w].y - WORLD[a].y;
    int q = dx * dx + dy * dy, r = 0;
    while ((r + 1) * (r + 1) <= q) r++;
    return r * 100 / 90;
}
static int far(int w) { return between(S.world, w); }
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
    if (S.cargo[RELICS] && v < .3f && !WORLD[w].lawless) return PATROL;
    int load = 0;
    for (int i = 0; i < GOODS; i++) load += S.cargo[i] * usual(i);
    return u < .12f + (load > 3000 ? .08f : 0) + (load > 15000 ? .06f : 0) + (WORLD[w].lawless || WORLD[S.world].lawless ? .1f : 0) + (job_now().risky ? .3f : 0) + .035f * SUN.danger ? PIRATES : CALM;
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
bool out_of_time(void) { return loan() && S.day > DAYS; }
int tribute(int who)
{
    int load = 0;
    for (int i = 0; i < GOODS; i++) load += S.cargo[i] * usual(i);
    if (who == PATROL) return S.cargo[RELICS] * usual(RELICS) / 4;
    return 60 + load / 8 + S.credits / 20;
}
int loot(void) { return 150 + trouble() * 12 + hash(4000, S.day, S.world) % 200; }
float guns(void) { static const float V[LEVELS] = { .042f, .062f, .09f, .13f }; return V[part(GUNS)] * SHIP[S.ship].guns / 100; }
int find_cargo(int g, int n)
{
    const int room = free_room();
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
    S.job = 0;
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

/* ---------- what there is where: nobody has everything ---------- */
#define P_(hold, engine, shield, guns) (hold | engine << 1 | shield << 2 | guns << 3)
#define S_(sparrow, dart, mule, warden, nova) (sparrow << 4 | dart << 5 | mule << 6 | warden << 7 | nova << 8)
bool is_base(int w) { return WORLD[w].kind == STATION; }
static uint32_t own(int w, int k) { uint32_t h = (WORLD[w].seed + (uint32_t)k * 7919) * 0x9E3779B1u; h ^= h >> 15; h *= 0x2C1B3C6Du; return h ^ h >> 13; } // a number that belongs to a place
static int sells(int w)
{
    static const uint16_t AT[PLACES] = {
        [VERDA] = P_(1, 0, 1, 0) | S_(1, 0, 1, 0, 0), [CINDER] = P_(1, 0, 0, 1), [NOVUM] = P_(1, 1, 1, 0) | S_(1, 1, 1, 0, 0), [OCHRE] = P_(0, 1, 0, 0) | S_(0, 1, 0, 0, 0),
        [GOLIATH] = P_(0, 1, 0, 1) | S_(0, 0, 0, 1, 0), [KNOT] = P_(0, 0, 1, 1), [WORLDS] = P_(1, 1, 1, 1) | S_(0, 1, 0, 1, 1), // Hale and Lumen: nothing at all
    };
    if (WORLD[w].kind == DRAWN || (is_base(w) && !S.sx && !S.sy)) return AT[w];
    const uint32_t h = own(w, 1);
    if (is_base(w)) return 15 | (16 << h % SHIPS | 16 << (h >> 8) % SHIPS | 16 << (h >> 16) % SHIPS);
    const bool city = WORLD[w].kind == CITY;
    if (!city && h % 5 < 2) return 0;
    int s = 1 << (h >> 4) % PARTS | 1 << (h >> 8) % PARTS | (city ? 1 << (h >> 12) % PARTS : 0);
    if (city || h >> 16 & 1) s |= 16 << (h >> 17) % SHIPS;
    if (city) s |= 16 << (h >> 22) % SHIPS;
    return s;
}
bool sells_part(int w, int p) { return sells(w) >> p & 1; }
bool sells_ship(int w, int k) { return sells(w) >> (4 + k) & 1; }
int ships_for_sale(int w) { int n = 0; for (int k = 0; k < SHIPS; k++) n += sells_ship(w, k); return n; }
static int nearest(int mask) { int best = -1; for (int w = 0; w < places; w++) if (w != S.world && sells(w) & mask && (best < 0 || far(w) < far(best))) best = w; return best; }
int where_part(int p) { return nearest(1 << p); }
int where_ships(void) { return nearest(31 << 4); }
int games(int w)
{
    static const uint8_t AT[PLACES] = { [NOVUM] = REELS, [OCHRE] = DICE, [KNOT] = DICE | ROCKET, [WORLDS] = DICE | REELS | ROCKET };
    if (WORLD[w].kind == DRAWN) return AT[w];
    if (is_base(w)) return DICE | REELS | ROCKET;
    const uint32_t h = own(w, 2);
    return WORLD[w].lawless ? DICE | (h & 1 ? REELS : ROCKET) : h % 4 == 0 ? 1 << (h >> 8) % 3 : 0;
}
int most_to_bet(int w) { return (is_base(w) ? 5000 : WORLD[w].lawless ? 2000 : 500) * (SUN.out < 4 ? 1 : 2); }

/* ---------- jobs: one at a time, made from when they were offered ---------- */
#define WEEK 5
static job_t job_of(int term, int slot)
{
    static const char *const W[3][4] = { { "Mail", "Seeds", "Spare parts", "Books" }, { "Machines", "Furniture", "Solar panels", "Robots" }, { "Sealed boxes", "Odd statues", "Humming crates", "Unmarked tins" } };
    const uint32_t h = hash(6000 + slot, term, 0);
    job_t j = { true, slot == 2, h % worlds, 0, 0, 0, W[slot][h >> 8 & 3] };
    const int way = between(worlds, j.to), k = h >> 16;
    j.n = slot == 0 ? 5 + k % 8 : slot == 1 ? 16 + k % 25 : 8 + k % 10;
    j.pay = j.n * (16 + way / 10) * (slot == 2 ? 2 : 1) * (100 + trouble() / 30 * 25) / 100 + 60; j.pay -= j.pay % 5;
    j.last = term * WEEK + WEEK + 1 + (way + 99) / 100 + (slot == 1);
    return j;
}
job_t job_now(void)
{
    const int now = S.day / WEEK, term = now - ((now - (S.job >> 2)) & 31);
    if (!(S.job & 128) || term < 0 || places == worlds) return (job_t){ 0 };
    job_t j = job_of(term, S.job & 3);
    return S.day > j.last + 20 ? (job_t){ 0 } : j;
}
job_t job_offer(int slot) // each only once
{
    const int term = S.day / WEEK;
    job_t j = { 0 };
    if (is_base(S.world)) { j = job_of(term, slot); if (S.done >> 3 == (term & 31) && S.done >> slot & 1) j.on = false; }
    return j;
}
bool job_take(int slot)
{
    const job_t j = job_offer(slot);
    if (!j.on || job_now().on || j.n > free_room()) return false;
    const int term = S.day / WEEK & 31;
    S.job = 128 | term << 2 | slot;
    S.done = term << 3 | (S.done >> 3 == term ? S.done & 7 : 0) | 1 << slot;
    return true;
}
void job_drop(void) { S.job = 0; }
int job_arrive(bool *late)
{
    const job_t j = job_now();
    if (!j.on || j.to != S.world) return 0;
    S.job = 0;
    *late = S.day > j.last;
    const int pay = *late ? j.pay * 2 / 5 : j.pay;
    S.credits += pay;
    return pay;
}

/* ---------- a starbase has no market: goods for goods, and the house keeps a part ---------- */
int swap_value(int g) { const int v = (int)(usual(g) * (.86f + .28f * unit(hash(7000, g, S.day / 4))) + .5f); return v; }
int swap_gets(int give, int get, int n) { return n * swap_value(give) * 92 / 100 / swap_value(get); }
int swap_most(int give, int get)
{
    if (give == get) return 0;
    int n = S.cargo[give];
    while (n && (swap_gets(give, get, n) - n > free_room() || S.cargo[get] + swap_gets(give, get, n) > 255)) n--;
    return swap_gets(give, get, n) ? n : 0;
}
void swap(int give, int get, int n)
{
    const int m = swap_gets(give, get, n), paid = S.paid[get] * S.cargo[get] + S.paid[give] * n;
    if (give == get || n > swap_most(give, get) || m < 1) return;
    S.cargo[give] -= n; S.cargo[get] += m;
    const int each = paid / S.cargo[get]; S.paid[get] = each > 65535 ? 65535 : each;
}
