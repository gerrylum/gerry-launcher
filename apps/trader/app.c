// Star Freight: the screens. The rules are in game.c, flying in flight.c, the drawing in art.c.
#include <math.h>
#include <string.h>
#include "art.h"
#include "flight.h"
#define WHITE 0xFFFFFF
#define SOFT 0xAEB6C8
#define GOOD_ 0x6CF0A8
#define BAD 0xFF8A6A
#define GOLD 0xFFD36A
#define DARK 0x0B0D14
#define MID (SCR_W / 2)
static const os_t *os;
static int SMALL, BODY, BIG, HUGE_, pic[GOOD_SIZES][GOODS], sign[SIGNS];
static enum { TITLE, INTRO, DOCK, MARKET, DEAL, YARD, MAP, DEST, MEET, FLY, BANK, OVER } page;
static bool ready, moving = true, autopilot, traded;
static int chosen, amount, target, foe, sel;
static float want, age, clock_, toast_left, sound_in;
static char toast[44], line[64];
static uint32_t toast_rgb;
static struct { int world; float x, y, r, turn; } ball; // the world on the screen moves and grows from page to page
enum { A_NEW, A_GO_ON, A_INTRO, A_MARKET, A_YARD, A_MAP, A_BACK, A_DOCK, A_FLY, A_AUTO, A_PAY, A_FIGHT, A_RUN, A_BANK, A_LOAN, A_LESS, A_MORE, A_NONE, A_ALL, A_DEAL, A_REPAIR, A_BUY, A_STEER, A_GOOD = 40, A_WORLD = 50, A_PART = 60 };

static float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static void knock(float speed, float pitch, bool sharp) { const knock_t k = { speed, 0, pitch, sharp }; os->knock(&k); }
static void keep(void) { os->save(&S, sizeof S); }
static const char *num(char *s, int v) // 12345 -> 12,345
{
    char t[16]; int n = 0, k = 0; const bool minus = v < 0; uint32_t u = minus ? -(uint32_t)v : v;
    do { if (n % 4 == 3) t[n++] = ','; t[n++] = '0' + u % 10; u /= 10; } while (u);
    if (minus) s[k++] = '-';
    while (n) s[k++] = t[--n];
    s[k] = 0;
    return s;
}
static void say(uint32_t rgb, const char *s) { os->print(toast, sizeof toast, "%s", s); toast_rgb = rgb; toast_left = 3.4f; }
static void go(int p) { page = p; age = 0; moving = true; os->sound_soon(); }

/* ---------- pieces ---------- */
static int id;
static void text(const char *s, float x, float y, int font, uint32_t c, int align) { os->text(id++, s, x, y, font, c, 1, align); }
static void box(float x, float y, float w, float h, float r, uint32_t c, float al) { os->box(id++, x, y, w, h, r, c, al); }
static uint32_t tint(void) { return WORLD[page == DEST || page == FLY ? target : S.world].tint; }
static void button(float x, float y, float w, float h, const char *s, int act, bool strong, bool on)
{
    box(x, y, w, h, 20, strong && on ? tint() : WHITE, strong && on ? 1 : on ? .15f : .06f);
    text(s, x + w / 2, y + h / 2 + 1, BODY, strong && on ? DARK : on ? WHITE : 0x6a7080, ALIGN_MIDDLE);
    if (on) os->touch(x - 4, y - 4, w + 8, h + 8, act, TOUCH_TAP);
}
static void head(const char *s, int back)
{
    char n[16];
    os->stencil(id++, sign[SIGN_BACK], 26, 32, WHITE, 1);
    os->touch(0, 0, 200, 66, back, TOUCH_TAP);
    text(s, 46, 33, BODY, WHITE, ALIGN_LEFT);
    text(num(n, S.credits), SCR_W - 20, 33, BODY, GOLD, ALIGN_RIGHT);
}
static void tell(float y) // the toast, or nothing
{
    if (toast_left <= 0) return;
    const float w = os->text_width(toast, SMALL) + 36;
    box(MID - w / 2, y - 19, w, 38, 19, 0x141824, .92f); text(toast, MID, y + 1, SMALL, toast_rgb, ALIGN_MIDDLE);
}
static const char *dear(char *s, size_t n, const news_t *w) { os->print(s, n, "%s: %s %s", w->what, GOOD[w->good].name, w->dear ? "wanted" : "cheap"); return s; }

/* ---------- pages ---------- */
static void view_title(void)
{
    text("Star", MID, 252, HUGE_, WHITE, ALIGN_MIDDLE);
    text("Freight", MID, 302, HUGE_, GOLD, ALIGN_MIDDLE);
    if ((S.flags & STARTED) && !(S.flags & LOST)) { button(14, 350, 166, 66, "Continue", A_GO_ON, true, true); button(188, 350, 166, 66, "New game", A_INTRO, false, true); }
    else button(74, 350, 220, 66, "Start", A_INTRO, true, true);
}
static void view_intro(void)
{
    text("Your own ship!", MID, 60, BIG, WHITE, ALIGN_MIDDLE);
    text("It cost a loan of 20,000.", MID, 218, BODY, WHITE, ALIGN_MIDDLE);
    text("You have 60 days to pay.", MID, 250, BODY, GOLD, ALIGN_MIDDLE);
    text("Buy where things are cheap,", MID, 294, SMALL, SOFT, ALIGN_MIDDLE);
    text("sell where they are wanted.", MID, 320, SMALL, SOFT, ALIGN_MIDDLE);
    button(74, 352, 220, 66, "Let's go", A_NEW, true, true);
}
static void view_dock(void)
{
    char a[24];
    const world_t *w = &WORLD[S.world];
    os->print(line, sizeof line, "Day %d", S.day); text(line, 24, 32, BODY, WHITE, ALIGN_LEFT);
    text(num(a, S.credits), SCR_W - 24, 32, BODY, GOLD, ALIGN_RIGHT);
    text(w->name, MID, 246, BIG, WHITE, ALIGN_MIDDLE);
    const char *about = w->about; uint32_t c = SOFT;
    for (int i = 0; i < 2; i++) { const news_t n = news(i); if (n.on && n.world == S.world) about = dear(line, sizeof line, &n), c = GOLD; }
    text(about, MID, 278, SMALL, c, ALIGN_MIDDLE);
    char b[48];
    if (S.loan && S.credits >= S.loan) { box(44, 297, 280, 40, 20, GOLD, 1); text("Pay off your loan", MID, 318, SMALL, DARK, ALIGN_MIDDLE); }
    else {
        if (S.loan) os->print(b, sizeof b, "Loan %s, %d days left", num(a, S.loan), DAYS - S.day < 0 ? 0 : DAYS - S.day); else os->print(b, sizeof b, "Free trader, worth %s", num(a, worth()));
        text(b, MID, 312, SMALL, S.loan && DAYS - S.day < 12 ? BAD : SOFT, ALIGN_MIDDLE);
    }
    if (S.loan) os->touch(40, 292, 288, 46, A_BANK, TOUCH_TAP);
    static const struct { const char *s; int sign, act; } T[3] = { { "Market", SIGN_TRADE, A_MARKET }, { "Ship", SIGN_SHIP, A_YARD }, { "Travel", SIGN_MAP, A_MAP } };
    for (int i = 0; i < 3; i++) {
        const float x = 12 + i * 117; const bool first = (traded ? 2 : 0) == i;
        box(x, 342, 110, 84, 22, first ? tint() : WHITE, first ? 1 : .15f);
        os->stencil(id++, sign[T[i].sign], x + 55, 369, first ? DARK : WHITE, 1); text(T[i].s, x + 55, 407, SMALL, first ? DARK : WHITE, ALIGN_MIDDLE);
        os->touch(x - 3, 338, 117, 100, T[i].act, TOUCH_TAP);
    }
    if (S.hull < 40) { os->box(id++, 232, 350, 14, 14, 7, BAD, 1); }
    tell(68);
}
static void view_market(void)
{
    char a[20];
    head("Market", A_DOCK);
    // the hold, in the colours of what is in it
    static const uint32_t C[GOODS] = { 0x4fbcf2, 0xf2553c, 0xe8b04a, 0xff7cae, 0x4fd8b0, 0xb070f0 };
    const float one = 344.f / hold_size(); float x = 12;
    box(12, 62, 344, 8, 4, WHITE, .15f);
    for (int g = 0; g < GOODS; g++) if (S.cargo[g]) { box(x, 62, S.cargo[g] * one, 8, 4, C[g], 1); x += S.cargo[g] * one; } else id++;
    for (int g = 0; g < GOODS; g++) {
        const float X = g & 1 ? 188 : 12, Y = 82 + g / 2 * 116; const int p = price(S.world, g), u = usual(g), n = S.cargo[g];
        box(X, Y, 168, 108, 22, WHITE, n ? .17f : .1f);
        os->picture(id++, pic[1][g], X + 40, Y + 40, 1);
        text(num(a, p), X + 154, Y + 31, BODY, WHITE, ALIGN_RIGHT);
        const bool lo = p * 100 < u * 92, hi = p * 100 > u * 108;
        if (lo || hi) { os->stencil(id++, sign[hi ? SIGN_UP : SIGN_DOWN], X + 145, Y + 56, hi ? BAD : GOOD_, 1); } else id++;
        text(GOOD[g].name, X + 14, Y + 88, SMALL, n ? WHITE : SOFT, ALIGN_LEFT);
        if (n) { os->print(line, sizeof line, "%d", n); text(line, X + 154, Y + 88, BODY, price_sell(S.world, g) > S.paid[g] ? GOOD_ : WHITE, ALIGN_RIGHT); } else id++;
        os->touch(X - 4, Y - 4, 176, 116, A_GOOD + g, TOUCH_TAP);
    }
    tell(66);
}
static void view_deal(void)
{
    char a[20], b[20];
    const int g = chosen, n = S.cargo[g], most = most_to_buy(g), p = price(S.world, g), u = usual(g);
    head(GOOD[g].name, A_MARKET);
    os->picture(id++, pic[2][g], MID, 112, 1);
    text("You have", 62, 92, SMALL, SOFT, ALIGN_MIDDLE); os->print(line, sizeof line, "%d", n); text(line, 62, 122, BODY, WHITE, ALIGN_MIDDLE);
    if (n) { os->print(line, sizeof line, "paid %s", num(a, S.paid[g])); text(line, 62, 150, SMALL, SOFT, ALIGN_MIDDLE); }
    text("Price", 306, 92, SMALL, SOFT, ALIGN_MIDDLE); text(num(a, p), 306, 122, BODY, p * 100 < u * 92 ? GOOD_ : p * 100 > u * 108 ? BAD : WHITE, ALIGN_MIDDLE);
    os->print(line, sizeof line, "usual %s", num(a, u)); text(line, 306, 150, SMALL, SOFT, ALIGN_MIDDLE);
    // the amount: a bar from all of it sold to all that fits bought
    os->print(line, sizeof line, "%s%d", amount > 0 ? "+" : "", amount); text(line, MID, 198, HUGE_, amount > 0 ? tint() : amount < 0 ? GOOD_ : WHITE, ALIGN_MIDDLE);
    const float all = n + most > 0 ? n + most : 1, L = 30, W = 308, zero = L + W * n / all, at = L + W * (n + amount) / all;
    box(L, 246, W, 12, 6, WHITE, .16f);
    if (amount) box(amount > 0 ? zero : at, 246, fabsf(at - zero), 12, 6, amount > 0 ? tint() : GOOD_, 1);
    if (n && most) box(zero - 2, 240, 4, 24, 2, WHITE, .6f);
    box(at - 17, 235, 34, 34, 17, WHITE, 1);
    os->touch(0, 168, MID, 116, A_LESS, TOUCH_DRAG); os->touch(MID, 168, MID, 116, A_MORE, TOUCH_DRAG);
    button(12, 290, 168, 52, "Sell all", A_NONE, false, n > 0); button(188, 290, 168, 52, "Fill up", A_ALL, false, most > 0);
    if (amount) os->print(line, sizeof line, amount > 0 ? "Buy for %s" : "Sell for %s", num(b, deal(g, amount))); else os->print(line, sizeof line, n ? "Slide to buy or sell" : most ? "Slide to buy" : cargo_count() >= hold_size() ? "Your hold is full" : "Too expensive");
    button(12, 352, 344, 70, line, A_DEAL, true, amount != 0);
    if (!amount) id--;
}
static void view_yard(void)
{
    char a[20];
    head("Your ship", A_DOCK);
    for (int i = 0; i < PARTS; i++) {
        const float X = i & 1 ? 188 : 12, Y = 190 + i / 2 * 82; const int l = part(i); const bool on = sel == i;
        box(X, Y, 168, 74, 20, on ? tint() : WHITE, on ? .38f : .12f);
        text(PART[i].name, X + 14, Y + 24, SMALL, WHITE, ALIGN_LEFT);
        for (int k = 0; k < LEVELS; k++) box(X + 104 + k * 14, Y + 18, 10, 12, 3, k <= l ? tint() : WHITE, k <= l ? 1 : .2f);
        text(PART[i].does[l], X + 14, Y + 52, SMALL, SOFT, ALIGN_LEFT);
        os->touch(X - 4, Y - 4, 176, 82, A_PART + i, TOUCH_TAP);
    }
    if (sel >= 0) {
        const int l = part(sel);
        if (l + 1 == LEVELS) { text("The best there is", MID, 390, BODY, SOFT, ALIGN_MIDDLE); return; }
        text(PART[sel].does[l + 1], 20, 378, SMALL, WHITE, ALIGN_LEFT); text("is next", 20, 404, SMALL, SOFT, ALIGN_LEFT);
        os->print(line, sizeof line, "Buy %s", num(a, PART[sel].cost[l + 1])); button(166, 358, 190, 66, line, A_BUY, true, S.credits >= (int)PART[sel].cost[l + 1]);
    } else {
        os->print(line, sizeof line, "Hull %d%%", S.hull); text(line, 20, 374, SMALL, S.hull < 40 ? BAD : WHITE, ALIGN_LEFT);
        box(20, 394, 128, 10, 5, WHITE, .16f); box(20, 394, 128 * S.hull / HULL, 10, 5, S.hull < 40 ? BAD : GOOD_, 1);
        if (S.hull < HULL) { os->print(line, sizeof line, "Repair %s", num(a, repair_cost())); button(166, 358, 190, 66, line, A_REPAIR, true, S.credits > 6); } else text("In good shape", 262, 392, SMALL, SOFT, ALIGN_MIDDLE);
    }
}
static void view_map(void)
{
    char a[20];
    os->stencil(id++, sign[SIGN_BACK], 26, 32, WHITE, 1); os->touch(0, 0, 200, 66, A_DOCK, TOUCH_TAP);
    os->print(line, sizeof line, "Day %d", S.day); text(line, 46, 33, BODY, WHITE, ALIGN_LEFT);
    text(num(a, S.credits), SCR_W - 20, 33, BODY, GOLD, ALIGN_RIGHT);
    const int load = cargo_count(), was = load ? cargo_paid() : 0;
    for (int w = 0; w < WORLDS; w++) {
        const world_t *d = &WORLD[w]; const bool here = w == S.world;
        const float y = d->y + d->r + 16;
        if (here) os->ring(id++, d->x, d->y, d->r + 8, 2, 1, WHITE, .9f); else id++;
        text(d->name, d->x, y, SMALL, here ? WHITE : SOFT, ALIGN_MIDDLE);
        if (load && !here) { const int win = cargo_worth(w) - was; os->print(line, sizeof line, "%s%s", win >= 0 ? "+" : "", num(a, win)); text(line, d->x, y + 21, SMALL, win > 0 ? GOOD_ : BAD, ALIGN_MIDDLE); } else id++;
        bool hot = false; for (int i = 0; i < 2; i++) { const news_t n = news(i); hot |= n.on && n.world == w; }
        if (hot) os->box(id, d->x + d->r - 4, d->y - d->r - 6, 16, 16, 8, GOLD, 1);
        id++;
        os->touch(d->x - 48, d->y - 44, 96, 100, here ? A_DOCK : A_WORLD + w, TOUCH_TAP);
    }
}
static void view_dest(void)
{
    char a[20];
    const world_t *w = &WORLD[target];
    head("Travel", A_MAP);
    text(w->name, MID, 180, BIG, WHITE, ALIGN_MIDDLE);
    const int d = days_to(target);
    os->print(line, sizeof line, "%d day%s, fuel %d", d, d == 1 ? "" : "s", fuel_to(target)); text(line, MID, 212, SMALL, SOFT, ALIGN_MIDDLE);
    const char *k[2] = { "Cheap there", "Wanted there" };
    for (int s = 0; s < 2; s++) {
        const float X = s ? 188 : 12; int n = 0;
        box(X, 232, 168, 78, 20, WHITE, .1f); text(k[s], X + 84, 251, SMALL, s ? BAD : GOOD_, ALIGN_MIDDLE);
        int of[GOODS]; for (int g = 0; g < GOODS; g++) if (s ? w->makes[g] < 0 : w->makes[g] > 0) of[n++] = g;
        if (n > 4) n = 4;
        for (int i = 0; i < n; i++) os->picture(id + i, pic[0][of[i]], X + 84 + (i - (n - 1) / 2.f) * 38, 285, 1);
        id += 4;
    }
    news_t hot = { 0 }; for (int i = 0; i < 2; i++) { const news_t n = news(i); if (n.on && n.world == target) hot = n; }
    if (hot.on) text(dear(line, sizeof line, &hot), MID, 332, SMALL, GOLD, ALIGN_MIDDLE);
    else if (cargo_count()) { const int win = cargo_worth(target) - cargo_paid(); os->print(line, sizeof line, "Your cargo: about %s%s", win >= 0 ? "+" : "", num(a, win)); text(line, MID, 332, SMALL, win > 0 ? GOOD_ : BAD, ALIGN_MIDDLE); }
    else text("Your hold is empty", MID, 332, SMALL, SOFT, ALIGN_MIDDLE);
    button(12, 354, 168, 70, "Fly", A_FLY, true, true);
    box(188, 354, 168, 70, 20, WHITE, .15f); text("Autopilot", 272, 377, SMALL, S.credits >= auto_to(target) ? WHITE : 0x6a7080, ALIGN_MIDDLE); text(num(a, auto_to(target)), 272, 402, SMALL, GOLD, ALIGN_MIDDLE);
    if (S.credits >= auto_to(target)) os->touch(184, 350, 176, 80, A_AUTO, TOUCH_TAP);
}
static void view_meet(void)
{
    char a[20];
    const bool cop = foe == PATROL; const int t = tribute(foe);
    text(cop ? "Patrol!" : "Pirates!", MID, 226, BIG, cop ? 0x9fc4ff : BAD, ALIGN_MIDDLE);
    os->print(line, sizeof line, cop ? "Relics? The fine is %s." : "They want %s credits.", num(a, t)); text(line, MID, 264, SMALL, WHITE, ALIGN_MIDDLE);
    text(cop ? "Or they take the relics." : t > S.credits ? "You don't have that much." : "Or they will take it.", MID, 290, SMALL, SOFT, ALIGN_MIDDLE);
    const char *w[3] = { "Pay", cop ? "Give up" : "Fight", "Run" }, *u[3] = { a, cop ? "the relics" : PART[GUNS].does[part(GUNS)], "Hold tight" };
    for (int i = 0; i < 3; i++) {
        const float x = 12 + i * 117; const bool on = i || t <= S.credits, first = i == (cop && t <= S.credits ? 0 : 1);
        box(x, 326, 110, 96, 22, first ? cop ? 0x9fc4ff : BAD : WHITE, first ? 1 : on ? .15f : .06f);
        text(w[i], x + 55, 360, BODY, first ? DARK : on ? WHITE : 0x6a7080, ALIGN_MIDDLE); text(u[i], x + 55, 392, SMALL, first ? DARK : on ? SOFT : 0x6a7080, ALIGN_MIDDLE);
        if (on) os->touch(x - 3, 320, 117, 110, (int[]){ A_PAY, A_FIGHT, A_RUN }[i], TOUCH_TAP);
    }
}
static void view_fly(void)
{
    char a[20];
    os->touch(0, 0, SCR_W, SCR_H, A_STEER, TOUCH_DRAG); os->touch(0, 0, 0, 0, A_STEER, TOUCH_ALL);
    box(28, 24, 130, 10, 5, WHITE, .2f); box(28, 24, 130 * S.hull / HULL, 10, 5, S.hull < 40 ? BAD : GOOD_, 1);
    if (F.kind == FIGHT) { box(210, 24, 130, 10, 5, WHITE, .2f); box(210, 24, 130 * F.foe_left, 10, 5, BAD, F.foe_left > 0); }
    else { const float q = clampf(F.t / F.last, 0, 1); box(210, 27, 130, 4, 2, WHITE, .25f); box(210 + 124 * q - 3, 22, 14, 14, 7, tint(), 1); }
    text("Hull", 28, 50, SMALL, SOFT, ALIGN_LEFT); text(F.kind == FIGHT ? F.foe == COP ? "Patrol" : "Pirate" : WORLD[target].name, 340, 50, SMALL, SOFT, ALIGN_RIGHT);
    if (F.found) { os->print(line, sizeof line, "+%s", num(a, F.found)); text(line, MID, 50, BODY, GOOD_, ALIGN_MIDDLE); }
    const char *s = F.dead ? "Your ship breaks up!" : F.beaten ? "Got them!" : F.t < 3.2f ? F.kind == FIGHT ? "Keep them in your sights" : F.kind == CHASE ? "Dodge! Every hit costs cargo" : S.flags & SEEN_FLY ? 0 : "Drag or tilt to steer" : 0;
    if (s) { const float w = os->text_width(s, SMALL) + 36; box(MID - w / 2, 384, w, 40, 20, 0x10131c, .8f); text(s, MID, 405, SMALL, WHITE, ALIGN_MIDDLE); }
}
static void view_bank(void)
{
    char a[20], b[20];
    head("Your loan", A_DOCK);
    text(num(a, S.loan), MID, 130, HUGE_, GOLD, ALIGN_MIDDLE);
    const int d = DAYS - S.day; os->print(line, sizeof line, "%d day%s left to pay", d < 0 ? 0 : d, d == 1 ? "" : "s"); text(line, MID, 180, BODY, d < 12 ? BAD : WHITE, ALIGN_MIDDLE);
    box(30, 222, 308, 14, 7, WHITE, .16f); box(30, 222, 308 * clampf((float)S.credits / LOAN, .045f, 1), 14, 7, GOLD, 1);
    if (S.credits < S.loan) { os->print(line, sizeof line, "You still need %s", num(b, S.loan - S.credits)); text(line, MID, 264, SMALL, SOFT, ALIGN_MIDDLE); text("After day 60 the bank", MID, 302, SMALL, SOFT, ALIGN_MIDDLE); text("takes your ship.", MID, 328, SMALL, SOFT, ALIGN_MIDDLE); }
    else text("You can be free today.", MID, 276, BODY, WHITE, ALIGN_MIDDLE);
    button(12, 352, 344, 70, "Pay it all", A_LOAN, true, S.credits >= S.loan);
}
static void view_over(void)
{
    char a[20];
    const bool won = S.flags & WON;
    text(won ? "You are free!" : "Time is up", MID, 226, BIG, won ? GOLD : BAD, ALIGN_MIDDLE);
    if (won) os->print(line, sizeof line, "The ship is yours, on day %d.", S.day); else os->print(line, sizeof line, "The bank takes your ship.");
    text(line, MID, 264, SMALL, WHITE, ALIGN_MIDDLE);
    if (won) text("How rich can you get?", MID, 294, SMALL, SOFT, ALIGN_MIDDLE);
    else { os->print(line, sizeof line, "You had %s of 20,000.", num(a, S.credits)); text(line, MID, 294, SMALL, SOFT, ALIGN_MIDDLE); }
    button(54, 350, 260, 70, won ? "Keep trading" : "Try again", won ? A_DOCK : A_INTRO, true, true);
}

/* ---------- what happens ---------- */
static void arrive(void)
{
    char a[20], b[48];
    const int found = F.found, hits = F.hits, lost = F.lost;
    const bool flew = page == FLY;
    travel(target); traded = false;
    if (flew && F.dead) { wreck(); say(BAD, "Towed in. The cargo is gone."); }
    else if (flew && F.beaten) { const int l = loot(); S.credits += l; os->print(b, sizeof b, "Pirate beaten: +%s", num(a, l)); say(GOOD_, b); }
    else if (flew && lost) { os->print(b, sizeof b, "Got away. %d crates lost.", lost); say(BAD, b); }
    else if (flew && F.kind == CHASE) say(GOOD_, "You got away!");
    else if (found) { S.credits += found; os->print(b, sizeof b, "Salvage: +%s", num(a, found)); say(GOOD_, b); }
    else if (flew && !hits) say(GOOD_, "A clean flight!");
    memset(&F, 0, sizeof F);
    if (out_of_time()) { S.flags |= LOST; go(OVER); } else go(DOCK);
    if (worth() > S.best) S.best = worth();
    keep();
}
static void depart(bool by_itself)
{
    autopilot = by_itself;
    foe = meets(target);
    if (by_itself) S.credits -= auto_to(target);
    if (foe != CALM) { go(MEET); knock(12, .7f, false); return; }
    if (by_itself) { arrive(); return; }
    flight_start(TRIP, target, 0); go(FLY);
}
static bool start(const void *was, size_t n)
{
    int f[TYPES];
    for (int i = 0; i < TYPES; i++) f[i] = os->add_font(TYPE[i].height, TYPE[i].glyphs, (const glyph_t *)(art + TYPE[i].at), TYPE[i].kerns, (const kern_t *)(art + TYPE[i].kern_at), art);
    SMALL = f[0]; BODY = f[1]; BIG = f[2]; HUGE_ = f[3];
    const uint8_t *p = art + AT_GOODS;
    for (int s = 0; s < GOOD_SIZES; s++) for (int g = 0; g < GOODS; g++) { const int k = GOOD_W[s] * GOOD_W[s]; pic[s][g] = os->add_picture(GOOD_W[s], GOOD_W[s], (const uint16_t *)p, p + k * 2); p += k * 3; }
    for (int i = 0; i < SIGNS; i++) sign[i] = os->add_picture(SIGN[i].w, SIGN[i].w, 0, art + SIGN[i].at);
    if (!game_load(was, n)) memset(&S, 0, sizeof S);
    page = TITLE; ball.world = -1;
    return HUGE_ >= 0 && sign[SIGNS - 1] >= 0;
}
static void show(void) { moving = true; art_all(); }
static void scratch(void *mem) { ready = art_memory(mem, APP_SCRATCH); moving = true; }
static bool back(void)
{
    switch (page) {
    case TITLE: return false;
    case DEAL: go(MARKET); return true;
    case DEST: go(MAP); return true;
    case MARKET: case YARD: case MAP: case BANK: go(DOCK); return true;
    default: keep(); go(TITLE); return false;
    }
}
static void place_ball(float dt)
{
    float x = MID, y = 126, r = 88; int w = S.world;
    switch (page) {
    case TITLE: w = (S.flags & STARTED) ? S.world : OCHRE; y = 128; r = 92; break;
    case INTRO: case MARKET: case DEAL: case YARD: case MAP: case BANK: case MEET: case FLY: ball.world = -1; return;
    case DEST: w = target; y = 104; r = 54; break;
    case OVER: y = 118; r = 78; break;
    default: break;
    }
    if (w == GOLIATH) r *= .78f;
    if (ball.world != w) { ball.world = w; ball.x = x; ball.y = y; ball.r = r * .55f; ball.turn = w * .13f; }
    const float k = clampf(dt * 7, 0, 1);
    ball.x += (x - ball.x) * k; ball.y += (y - ball.y) * k; ball.r += (r - ball.r) * k; ball.turn += dt * .011f;
}
static bool step(float dt, double ms)
{
    if (dt > .05f) dt = .05f;
    clock_ += dt; if (clock_ > 1000) clock_ -= 1000;
    age += dt;
    const bool told = toast_left > 0;
    if (toast_left > 0) toast_left -= dt;
    place_ball(dt);
    if (page == FLY) {
        float tx, ty;
        os->tilt(&tx, &ty);
        for (int i = 0; i < 2; i++) { const typeof(F.heard) h = F.heard; flight_step(dt / 2, tx, ty); if (i) { F.heard.hit |= h.hit; F.heard.catch_ |= h.catch_; F.heard.boom |= h.boom; F.heard.shot |= h.shot; } }
        if ((sound_in -= dt) < 0) { sound_in = 1; os->sound_soon(); }
        if (F.heard.boom) { knock(20, .5f, false); knock(16, .7f, true); } else if (F.heard.hit) knock(17, .75f, false);
        if (F.heard.catch_) knock(6, 2.5f, true);
        if (F.heard.shot) knock(2.2f, 2, false);
        if (F.over) { S.flags |= SEEN_FLY; arrive(); }
        return true;
    }
    if (moving) { moving = false; return true; }
    return page != MARKET && page != DEAL && page != BANK ? true : told || age < .3f;
}
static void view(void)
{
    id = 0;
    os->canvas(id++, 0, 0, 0, SCR_W, SCR_H);
    static void (*const V[])(void) = { view_title, view_intro, view_dock, view_market, view_deal, view_yard, view_map, view_dest, view_meet, view_fly, view_bank, view_over };
    V[page]();
}
static int changed(int tag, rect_t *out)
{
    if (ball.world < 0) place_ball(0); // the page was changed after step() had a look
    if (!ready) { out[0] = (rect_t){ 0, 0, SCR_W, SCR_H }; return 1; }
    const int w = page == DEST || page == FLY || page == MEET ? target : page == TITLE && ball.world >= 0 ? ball.world : S.world;
    art_sky(page == INTRO ? 0x6a8cff : WORLD[w].tint, w);
    art_clear();
    switch (page) {
    case TITLE: art_ball(ball.world, ball.x, ball.y, ball.r, ball.turn, -.62f, -.38f, true); art_ship(TRADER, 262 + 6 * sinf(clock_ * .7f), 172 + 5 * sinf(clock_), 118, -.16f + .05f * sinf(clock_ * .8f), .32f, -.62f, .8f + .1f * sinf(clock_ * 31)); break;
    case DOCK: case DEST: case OVER: art_ball(ball.world, ball.x, ball.y, ball.r, ball.turn, -.62f, -.38f, true); break;
    case INTRO: art_ship(TRADER, MID, 138, 176, .1f * sinf(clock_ * .9f), .36f, clock_ * .7f, .7f); break;
    case YARD: art_ship(TRADER, MID, 118, 150, 0, .4f, clock_ * .7f, 0); break;
    case MEET: art_ship(foe == PATROL ? COP : RAIDER, MID + 8 * sinf(clock_ * 1.1f), 122 + 6 * sinf(clock_ * 1.7f), 190, .14f * sinf(clock_ * 1.1f), -.25f, 2.75f + .12f * sinf(clock_ * .8f), .9f); break;
    case MAP: for (int i = 0; i < WORLDS; i++) art_ball(i, WORLD[i].x, WORLD[i].y, WORLD[i].r * (i == GOLIATH ? .8f : 1), .1f * i + clock_ * .012f, -.62f, -.38f, true); break;
    case FLY: flight_draw(); art_all(); break;
    default: break;
    }
    return art_changed(out);
}
static void draw(int tag, uint16_t *px, int stride, rect_t c) { art_draw(px, stride, c); }

static void deal_now(void)
{
    char a[20], b[48];
    const int g = chosen, n = amount, all = deal(g, n), won = n < 0 ? all - S.paid[g] * -n : 0;
    trade(g, n); traded = true;
    if (n > 0) os->print(b, sizeof b, "%d %s on board", n, GOOD[g].name); else os->print(b, sizeof b, "%s %s", won >= 0 ? "Profit" : "Loss", num(a, won < 0 ? -won : won));
    say(n > 0 || won >= 0 ? GOOD_ : BAD, b);
    knock(9, n > 0 ? 1.1f : 2.2f, n < 0);
    keep(); go(MARKET);
}
static void set_amount(int n) { const int lo = -S.cargo[chosen], hi = most_to_buy(chosen); n = n < lo ? lo : n > hi ? hi : n; if (n != amount) knock(1.6f, 2.4f, true); amount = n; want = n; moving = true; }
static void tap(int act)
{
    if (act != A_STEER) knock(3, 1.9f, true);
    if (act >= A_PART) { sel = sel == act - A_PART ? -1 : act - A_PART; return; }
    if (act >= A_WORLD) { target = act - A_WORLD; go(DEST); return; }
    if (act >= A_GOOD) { chosen = act - A_GOOD; amount = 0; want = 0; toast_left = 0; go(DEAL); return; }
    switch (act) {
    case A_INTRO: go(INTRO); break;
    case A_NEW: { app_time_t t; os->now(&t); game_new((uint8_t)(clock_ * 60 + t.min * 7 + t.hour)); toast_left = 0; traded = false; keep(); go(DOCK); break; }
    case A_GO_ON: case A_DOCK: go(S.flags & LOST ? OVER : DOCK); break;
    case A_MARKET: go(MARKET); break;
    case A_YARD: sel = -1; go(YARD); break;
    case A_MAP: go(MAP); break;
    case A_BANK: go(BANK); break;
    case A_LOAN: if (pay_loan()) { knock(18, 1.6f, true); if (worth() > S.best) S.best = worth(); keep(); go(OVER); } break;
    case A_LESS: set_amount(amount - 1); break;
    case A_MORE: set_amount(amount + 1); break;
    case A_NONE: set_amount(-S.cargo[chosen]); break;
    case A_ALL: set_amount(most_to_buy(chosen)); break;
    case A_DEAL: if (amount) deal_now(); break;
    case A_REPAIR: repair(); knock(10, .9f, false); keep(); break;
    case A_BUY: if (sel >= 0 && buy_part(sel)) { knock(13, 1.3f, true); keep(); } break;
    case A_FLY: depart(false); break;
    case A_AUTO: depart(true); break;
    case A_PAY: S.credits -= tribute(foe); if (autopilot) { arrive(); break; } flight_start(TRIP, target, 0); go(FLY); break;
    case A_FIGHT: if (foe == PATROL) { S.cargo[RELICS] = 0; if (autopilot) { arrive(); break; } flight_start(TRIP, target, 0); } else flight_start(FIGHT, target, RAIDER); go(FLY); break;
    case A_RUN: flight_start(CHASE, target, foe == PATROL ? COP : RAIDER); go(FLY); break;
    }
}
static void drag(int act, float dx, float dy, bool end)
{
    if (act == A_STEER) { if (!end && page == FLY) flight_steer(dx, dy); return; }
    if ((act != A_LESS && act != A_MORE) || page != DEAL || end) return;
    const int n = S.cargo[chosen], all = n + most_to_buy(chosen);
    want = clampf(want + dx * clampf(all / 300.f, .04f, 1), -n, all - n);
    const float w = want; set_amount((int)floorf(want + .5f)); want = w;
}
const app_t *app_entry(const os_t *o)
{
    static const app_t app = { APP_API, start, show, scratch, 0, step, view, tap, drag, back, 0, 0, changed, draw };
    os = o;
    return &app;
}
