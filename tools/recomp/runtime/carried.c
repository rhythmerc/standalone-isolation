// What she has in her hand of what she carries: flares so far. The game holds, burns and counts them; where one is seen, when it is lit and how it is
// thrown is the player's own hand's (src/viewer/moments.h), who asks for it here, one thing after another. docs/SCENE.md, "What she carries".
#include "carried.h"
#include "own_view.h"
#include <string.h>

#define AT(type, address) (*(type*)(uintptr_t)(address))
#define P(x) ((uint64_t)(uintptr_t)(x))
enum { GAME = 0x4024F60, THROWN = 0x4024C80, NONE = 0x3840B80,
       BY_NAME = 0xBEEEB0, ADD = 0xC20020, HOLD = 0xC1F860, LIGHT = 0xBC1680, LEAVE = 0xC1EB00, TAKE_AWAY = 0xC1F510, ONE_FEWER = 0xBC15B0, SPAWN = 0xC06550, PIN = 0x1530570, PLACE_ITEM = 0x23EB87A,
       NAME_OF = 0x14FBD00, BURNT_DOWN = 0xC07FF0 };
enum { SLOTS = 34, MOST_THROWN = 128, IN_HAND = 9, KNOWN = 16, BURNS = 120 }; // seconds, the last
static const float STRIKES = 3.7f; // seconds: 3 till it burns, and its smoke comes to be

static uint64_t (*call)(uint64_t, const uint64_t[8]);
static void (*floats)(float, float);
void carried_begin(uint64_t (*how)(uint64_t, const uint64_t[8]), void (*with)(float, float)) { call = how, floats = with; }
static uint64_t run(uint64_t to, uint64_t a, uint64_t b, uint64_t c, uint64_t d) { return call(to, (const uint64_t[8]){a, b, c, d}); }

static uint32_t done, waited; // LiveAsk::number of the last that was; frames that the one after it has been tried for
static uint64_t inventory(void) { const uint64_t game = AT(uint64_t, GAME); return game ? AT(uint64_t, game + 0x88) : 0; }
static uint64_t flare(void) {
    static uint64_t of, is;
    const uint64_t game = AT(uint64_t, GAME), items = game ? AT(uint64_t, game + 0x80) : 0;
    if (items != of) of = items, is = 0;
    if (!is && items && call) is = run(BY_NAME, items, P("flare"), 0, 0);
    return is;
}
static int slot_of(uint64_t all, uint64_t item) {
    for (int i = 0; i < SLOTS; i++) if (AT(uint64_t, all + 0x68 + 0x20 * (uint64_t)i) == item && AT(int32_t, all + 0x78 + 0x20 * (uint64_t)i) > 0) return i;
    return -1;
}
static uint64_t weapons(void) { const uint64_t her = own_player(); return her ? AT(uint64_t, her + 0x1260) : 0; }
// (As the last of them is lit, the first of these two is none any more.)
static int held(uint64_t all, uint64_t item) { return item && AT(uint64_t, all + 0x50E0) == item && (AT(uint64_t, all + 0x5110) == item || AT(uint8_t, item + 0xA8)) && AT(uint64_t, all + 0x50E8) && weapons() && AT(uint64_t, weapons() + 8 * IN_HAND); }

static float burnt; // seconds that the one in her hand had burnt before the game believes it was lit
static float begins; // seconds more that the game strikes the one that was taken up burning: for so long the one it was is still there, and its fire is what is seen
static uint32_t was_it; // that one's number
static float left_of(uint64_t item) { return AT(float, item + 0xAC) - burnt; }

LiveHeld carried_now(void) {
    LiveHeld h = {.did = done};
    const uint64_t all = inventory(), item = all && own_player() ? flare() : 0;
    if (!item) return h;
    const int slot = slot_of(all, item);
    h.count = slot < 0 ? 0 : AT(uint32_t, all + 0x78 + 0x20 * (uint64_t)slot);
    if (held(all, item)) h.is = 1, h.lit = AT(uint8_t, item + 0xA8), h.left = left_of(item), h.begins = h.lit ? begins : 0;
    return h;
}

// Out of her hand, as the game does it when she takes something else (0xC1F93C on), but nothing is dropped by it: its list of what lies about burning is full for as long.
static void empty_hand(uint64_t all, uint64_t item) {
    const uint64_t list = AT(uint64_t, THROWN);
    uint8_t in_use[MOST_THROWN];
    for (int i = 0; i < MOST_THROWN; i++) in_use[i] = AT(uint8_t, list + 8 + 0x18 * (uint64_t)i), AT(uint8_t, list + 8 + 0x18 * (uint64_t)i) = 1;
    run(LEAVE, all, item, 0, 0);
    for (int i = 0; i < MOST_THROWN; i++) AT(uint8_t, list + 8 + 0x18 * (uint64_t)i) = in_use[i];
    AT(uint64_t, all + 0x5100) = 0;
    run(TAKE_AWAY, weapons(), IN_HAND, 1, 0);
    AT(uint64_t, all + 0x5110) = AT(uint64_t, all + 0x50E0) = 0;
}
static struct { uint32_t number; uint64_t slot, of; float left; } thrown[KNOWN]; // those of ours that still burn, by the number of what was asked; seconds
static int thrown_next, full; // full: she could carry no more
static int lies(uint32_t number) { // which of them, if the game still has it
    for (int i = 0; i < KNOWN; i++) if (thrown[i].slot && thrown[i].number == number) {
        if (AT(uint8_t, thrown[i].slot) && AT(uint64_t, thrown[i].slot + 8) == thrown[i].of && AT(uint64_t, thrown[i].of + 0x10)) return i;
        thrown[i].slot = 0; // (it has burnt down)
    }
    return -1;
}
// Away with it, as the game does as one has burnt down (0xC080F0).
static void end_it(int i) {
    uint64_t name[2] = {0};
    run(NAME_OF, P(name), AT(uint64_t, thrown[i].of + 0x10), 0, 0);
    run(BURNT_DOWN, AT(uint64_t, THROWN), P(name), 0, 0);
    thrown[i].slot = 0;
}
// Burning, into the world: as 0xC070D0, which has it lie where it is let go of.
static int throw_it(uint64_t item, const LiveAsk* ask) {
    const uint64_t list = AT(uint64_t, THROWN);
    int free = 0;
    while (free < MOST_THROWN && AT(uint8_t, list + 8 + 0x18 * (uint64_t)free)) free++;
    if (free == MOST_THROWN) return 0;
    const uint64_t slot = list + 8 + 0x18 * (uint64_t)free;
    float rows[12], goes[3];
    memcpy(rows, ask->rows, sizeof rows), memcpy(goes, ask->goes, sizeof goes);
    const float left = left_of(item);
    floats(left, left);
    call(SPAWN, (const uint64_t[8]){list, slot, AT(uint64_t, item + 0x90), P(rows), P(goes)});
    const uint64_t of = AT(uint64_t, slot + 8), entity = of ? AT(uint64_t, of + 0x10) : 0;
    if (!entity) return 0;
    uint64_t name[2] = {0}, by[2] = {of != AT(uint64_t, NONE) ? of : 0, 0};
    run(PIN, P(name), PLACE_ITEM, 0, 0);
    if (by[0]) __atomic_add_fetch((int32_t*)(uintptr_t)(of + 8), 1, __ATOMIC_SEQ_CST); // (that call gives it back)
    run(AT(uint64_t, AT(uint64_t, entity) + 0x220), entity, P(by), P(name), 0);
    thrown[thrown_next].left = left, thrown[thrown_next].number = ask->number, thrown[thrown_next].slot = slot, thrown[thrown_next].of = of, thrown_next = (thrown_next + 1) % KNOWN;
    return 1;
}

void carried_step(const LiveHead* head) {
    const LiveAsk* const ask = &head->ask;
    const uint64_t all = inventory(), item = call && all ? flare() : 0;
    static double before;
    const double now = own_clock(), dt = now - before;
    before = now;
    if (!own_paused() && dt < 0.5) for (int i = 0; i < KNOWN; i++) thrown[i].left -= (float)dt;
    if (begins > 0 && !own_paused() && ((begins -= (float)dt) <= 0 || !item || !held(all, item))) {
        const int i = own_first_person() ? lies(was_it) : -1;
        begins = 0;
        if (i >= 0) end_it(i);
    }
    if (item && burnt > 0 && own_first_person() && !own_paused() && held(all, item) && AT(uint8_t, item + 0xA8) && left_of(item) <= 0) empty_hand(all, item), burnt = 0; // (the game would have it burn for longer)
    if (!head->on || ask->number == done || !item || !weapons() || !AT(uint64_t, THROWN) || !own_first_person() || own_paused()) return;
    const int has = held(all, item), lit = has && AT(uint8_t, item + 0xA8);
    int is = 0;
    switch (ask->what) {
    case ASK_GIVE: run(ADD, all, item, 1, 0), is = 1; break;
    case ASK_HOLD: case ASK_LIGHT: case ASK_TAKE:
        if (ask->what == ASK_TAKE && !waited) { // (one more for the while: lighting takes one off)
            if (lit || lies(ask->of) < 0) { is = 1; break; }
            const int slot = slot_of(all, item), many = slot < 0 ? 0 : AT(int32_t, all + 0x78 + 0x20 * (uint64_t)slot);
            run(ADD, all, item, 1, 0);
            const int as = slot_of(all, item);
            full = as >= 0 && AT(int32_t, all + 0x78 + 0x20 * (uint64_t)as) == many;
        }
        if (!has) { const int slot = slot_of(all, item); if (slot >= 0) run(HOLD, all, (uint64_t)slot, 0, 0); } // (what is just being picked up is there a few frames later)
        else if (ask->what != ASK_HOLD && !lit) {
            const int i = ask->what == ASK_TAKE ? lies(ask->of) : -1;
            run(LIGHT, all, 0, 0, 0), burnt = 0, is = 1;
            if (i >= 0) burnt = BURNS - thrown[i].left, begins = STRIKES, was_it = ask->of;
            if (ask->what == ASK_TAKE && full) run(ADD, all, item, 1, 0); // (it was one of hers that was lit)
        }
        else is = 1;
        break;
    case ASK_THROW: if (lit && throw_it(item, ask)) empty_hand(all, item); is = 1; break;
    case ASK_AWAY: if (has && !lit) empty_hand(all, item); is = 1; break;
    case ASK_DROP: if (has && !lit) run(ONE_FEWER, all, 0, 0, 0), empty_hand(all, item); is = 1; break;
    default: is = 1;
    }
    if (is || ++waited > 90) done = ask->number, waited = 0;
}
