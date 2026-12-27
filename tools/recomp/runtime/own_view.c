// The game turns the player with a stick that speeds up as it is held, tilts her head with it, and walks her by her animation:
// slow to start and stop, swaying as she goes. In a headset the head looks by itself, and a walk is steady from its first
// frame to its last. So the game is told where she looks, for what she aims at and touches, and her step is made here.
#include "own_view.h"
#include "carried.h"
#include "ladder.h"
#include "terminal.h"
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { GAME = 0x4024F60, STATE = 0x4024F40, FOLLOW = 0x2412070, STANDING = 0x10, WALKING = 0x2E };
#define AT(type, address) (*(type*)(uintptr_t)(address))

static void (*ears)(double, double, int);
void own_ears(void (*to)(double right, double up, int mixed)) { ears = to; }
static void looks(const LiveHead* h, int mixed) { if (ears) ears((double)h->yaw, (double)fminf(fmaxf(h->pitch, -1.4137f), 1.4137f), mixed); } // (the game looks no further up or down: look())

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t came = PTHREAD_COND_INITIALIZER;
static LiveHead given;
static int news;
static double spoke; // when the headset last said something
void game_head(const LiveHead* head) {
    pthread_mutex_lock(&lock);
    given = *head, news = 1, spoke = own_clock();
    pthread_cond_signal(&came);
    pthread_mutex_unlock(&lock);
    if (head->on) looks(head, 0);
}
// A save that is loaded, or a level: she is another, or was gone, and for seconds no world was drawn. She is another as well once she
// has dressed at her locker, but there the world goes on. So it is asked with the world's first picture that has her in it again.
static uint32_t loads;
uint32_t own_loads(void) { return loads; }
void own_drawn(double seconds) {
    static double last = -1e9;
    static uint64_t was;
    const uint64_t player = own_player();
    if (!player) { was = 0; return; }
    if (player != was && seconds - last > 1.2) loads++;
    was = player, last = seconds;
}
// The game begins a frame as the headset has something new to say, so that it is acted on at once and shown in the headset's
// next frame. While a level loads the headset is quiet for a while (2 s or so), and the game goes on by itself, slower. If it is taken off with her in the
// world, that stands still until it is put on again: the sound card does as well, and all that the game would go on to start waits for it. Once, after
// four minutes of that, its mixer took more than half a core and the game stood for good, with a black picture.
void own_wait(void) {
    static int ready;
    if (!ready) {
        pthread_condattr_t a;
        pthread_condattr_init(&a), pthread_condattr_setclock(&a, CLOCK_MONOTONIC);
        pthread_cond_init(&came, &a), ready = 1;
    }
    struct timespec until;
    clock_gettime(CLOCK_MONOTONIC, &until);
    if ((until.tv_nsec += 42000000) >= 1000000000) until.tv_nsec -= 1000000000, until.tv_sec++;
    pthread_mutex_lock(&lock);
    while (!news && !pthread_cond_timedwait(&came, &lock, &until)) {}
    const double from = own_clock();
    if (!news && spoke > 0 && from - spoke > 3 && own_player()) {
        dprintf(2, "game: the headset is off, it waits\n");
        while (!news) pthread_cond_wait(&came, &lock);
        dprintf(2, "game: the headset is back after %.0f s\n", own_clock() - from); // (after more than a quarter of a second the game takes a step like any other: 0xbb7dd0)
    }
    news = 0;
    pthread_mutex_unlock(&lock);
}
static double heard;
double own_heard(void) { return heard; }
static LiveHead now_given(void) {
    pthread_mutex_lock(&lock);
    const LiveHead h = given;
    pthread_mutex_unlock(&lock);
    return h;
}

uint64_t own_player(void) {
    const uint64_t game = AT(uint64_t, GAME), all = game ? AT(uint64_t, game + 0x10) : 0;
    if (!all || !AT(uint32_t, all + 0x108)) return 0;
    const uint64_t list = AT(uint64_t, all + 0x100);
    return list ? AT(uint64_t, list) : 0;
}
static uint64_t follow_camera(void) { // the one that looks out of her eyes, when it is the one in use
    const uint64_t game = AT(uint64_t, GAME), cameras = game ? AT(uint64_t, game + 0xB0) : 0;
    const uint64_t follow = cameras ? AT(uint64_t, cameras + 0x350) : 0;
    return follow && AT(uint64_t, cameras + 0x348) == follow ? follow : 0;
}
int own_first_person(void) { return own_player() && follow_camera(); }
int own_paused(void) {
    const uint64_t state = AT(uint64_t, STATE);
    return state && (AT(uint32_t, state + 4) & 0x179FF);
}

static float pace = 2.4f; // the game's own for how she walks, crouches or runs (it is 0 as she stands)
float own_pace(void) { return pace; }

static void look(const LiveHead* h, uint64_t player) {
    AT(float, player + 0x174) = AT(float, player + 0x178) = remainderf(h->yaw, 6.2831853f);
    const uint64_t follow = follow_camera();
    for (uint32_t i = 0; i < AT(uint32_t, follow + 0x108) && i < 16; i++) {
        const uint64_t behavior = AT(uint64_t, follow + 0x80 + 8 * (uint64_t)i);
        if (!behavior || AT(uint64_t, behavior) != FOLLOW) continue;
        const float down = fminf(fmaxf(-h->pitch / 1.5707963f, -.9f), .9f); // (its own unit: 1 is straight down)
        AT(float, behavior + 0x22C) = AT(float, behavior + 0x234) = down;
        AT(float, behavior + 0x238) = AT(float, behavior + 0x23C) = remainderf(h->yaw, 6.2831853f); // (as she walks, her heading is taken from here)
    }
}
// The game has a clock of its own for scripts that slow time: 0x40254D0 says that it is on, 0x40254C0 is how fast it goes. Set to
// go faster while a scene plays with the player's eyes shut; and given back as it is found when a script has it.
static void clock_goes(float by) {
    static int ours;
    if (by > 1.01f) {
        if (!ours && AT(uint8_t, 0x40254D0)) return;
        AT(double, 0x40254C0) = by, AT(uint8_t, 0x40254D0) = 1, ours = 1;
    } else if (ours) AT(double, 0x40254C0) = 1, AT(uint8_t, 0x40254D0) = 0, ours = 0;
}
uint32_t own_doing(void) {
    const uint64_t player = own_player(), doing = player ? AT(uint64_t, player + 0x380) : 0;
    return doing ? AT(uint8_t, doing + 0x32) : 0;
}

void own_view_look(void) {
    const LiveHead h = now_given();
    // (Once she stands, the camera at her eyes is held up by a spring of the game's, taken in steps of a frame: with eight frames' time in one it
    // overshoots by more each time, and was still coming back up as she got control: seen as a crouch.)
    clock_goes(own_doing() == STANDING ? fminf(h.clock, 3) : h.clock);
    const int hers = h.on && own_first_person() && !own_paused();
    if (hers) look(&h, own_player()), looks(&h, 1);
}

static double moved[2], before[2]; // of LiveHead::went: with this step and without it
void own_went(double out[2]) { out[0] = before[0], out[1] = before[1]; } // (the physics takes a step only after the frame is drawn)

// She goes just as far as the eyes went since her last step, as the headset has shown it already: nothing is left to make up
// for when they stop. Walls, doors and floors are the game's as ever.
void own_view_step(void) {
    vent_falls(own_player());
    const LiveHead h = now_given();
    heard = h.at;
    const float by[2] = {(float)(h.went[0] - moved[0]), (float)(h.went[1] - moved[1])};
    before[0] = moved[0], before[1] = moved[1];
    moved[0] = h.went[0], moved[1] = h.went[1]; // (what she is not moved by is not kept for later)
    if (!h.on || !own_first_person() || own_paused()) return;
    const uint64_t player = own_player(), doing = AT(uint64_t, player + 0x380);
    look(&h, player);
    if (!doing) return;
    // What she does: only a plain stand or walk is ours. Climbing, vaulting and the like stay the animation's.
    const uint8_t what = AT(uint8_t, doing + 0x32);
    if (what != STANDING && what != WALKING) return;
    static int led;
    const float its = AT(float, doing + 0x60);
    if (what == WALKING && its > .1f && its < 12) pace = its;
    const int far = by[0] * by[0] + by[1] * by[1] > 1; // (a metre in one step: not walked)
    float step[2] = {far ? 0 : by[0], far ? 0 : by[1]};
    int hangs;
    const float on_ladder = ladder_step(&h, player, step, &hangs), up = hangs ? on_ladder : vent_step(&h, player, step), x = step[0], z = step[1]; // (into a vent and out of it: over the edge of its floor)
    if (AT(uint8_t, player + 0x268)) { // moved by a step in her own space
        const float s = sinf(AT(float, player + 0x174)), c = cosf(AT(float, player + 0x174));
        AT(float, player + 0x830) = c * x - s * z;
        AT(float, player + 0x838) = s * x + c * z;
        if (up || led || hangs) AT(float, player + 0x834) = up;
    } else { // by the animation: its speed over the world is left out (what it says of up and down is not), and how far added
        AT(float, player + 0x80) = AT(float, player + 0x88) = 0;
        AT(float, doing + 0x40) = x, AT(float, doing + 0x48) = z;
        if (!(AT(uint8_t, doing + 0x30) & 0x20)) AT(float, doing + 0x44) = 0;
        if (up || hangs) AT(float, doing + 0x44) = up;
        AT(uint8_t, doing + 0x30) = (uint8_t)((AT(uint8_t, doing + 0x30) & ~0x40) | 0x20);
    }
    led = up != 0;
}

// What can be used is in one table (0x4024C60): 1024 records of 0xB0 bytes from +0x78, each with its icon's place at +0x40, its thing's at +0x4C, and at
// +0xA6 whether it is taken (4), shown (1) and to be used (2): these say nothing of how far off it is. Each frame the game (0xC25EE0) sends rays from the
// eyes, 2.5 m along the picture's middle; the record whose thing they meet (+0x2C088, some frames later) glows, if it may (+0xA7: 0x10) and has something to, is
// prompted for and gets the button. It is told of one alone, what the hand points at, and the rays go there instead: so walls hide it and it is within
// reach, as ever. A thing that takes the card is never that, until the card is in it.
enum { USES = 0x4024C60, USE_COUNT = 1024, USE_SIZE = 0xB0, EYES = 0x4468320 + 0xF2B0 };
static const float kVentUp = .88f; // metres
static const float kKeeps = .25f, kTurn = .1f, kMissed = .8f; // seconds
static uint8_t kept[USE_COUNT];
static double missed[USE_COUNT]; // when the rays had not found it
static int asked = -1, chosen = -1, hiding; // asked: where the rays go; chosen: what they have met
static int turn;           // where at it they go,
static double since, last; // since when; when they last met it, or were first sent
static uint8_t ray_kept, glow_kept;
static float far_kept, along_kept[3];
static uint64_t use_at(int i) { return AT(uint64_t, USES) + 0x78 + USE_SIZE * (uint64_t)i; }
uint32_t own_used(void) { return (uint32_t)(chosen + 1); }
uint32_t own_used_is(void) { return chosen < 0 || !AT(uint64_t, USES) ? 0 : is_terminal(use_at(chosen)) ? LIVE_SCREEN : 0; }
static double clock_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec * 1e-9; }
double own_clock(void) { return clock_now(); }
static float apart(const float* a, const float* b) { return sqrtf((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2])); }
// How far off the hand's line a thing is, 0 right on it; below 0: it is not pointed at.
static float off_line(const LiveHead* h, const float* at) {
    const float far = apart(at, h->hand);
    if (far < .3f) return 0;
    const float ahead = (at[0] - h->hand[0]) * h->along[0] + (at[1] - h->hand[1]) * h->along[1] + (at[2] - h->hand[2]) * h->along[2];
    const float aside = sqrtf(fmaxf(far * far - ahead * ahead, 0));
    return ahead > 0 && (aside < .3f || aside < .36f * ahead) ? aside / far : -1; // (20 degrees; an icon need not be at its thing's middle)
}
static uint64_t eyes(void) { const uint64_t all = AT(uint64_t, EYES); return all ? AT(uint64_t, all + 0x10) : 0; } // the camera's place at +0xC0, the way it looks at +0xD0
// Where a thing's icon is, or how far up a vent its opening's middle is: a little behind it as seen from `eye`, where the game's own box for the rays is.
static void place_of(uint64_t one, const float* eye, float at[3]) {
    memcpy(at, (const void*)(uintptr_t)(one + 0x40), 12);
    if (!is_vent(one)) return;
    const float x = at[0] - eye[0], z = at[2] - eye[2], far = sqrtf(x * x + z * z), on = far > .05f ? .31f / far : 0;
    at[0] += x * on, at[1] += kVentUp, at[2] += z * on;
}
int own_dark(float at[3]) {
    if (chosen < 0 || !AT(uint64_t, USES)) return 0;
    const uint64_t one = use_at(chosen), glows = AT(uint64_t, one + 0x78);
    if (!(AT(uint8_t, one + 0xA6) & 4)) return 0;
    if (!eyes()) return 0;
    place_of(one, (const float*)(uintptr_t)(eyes() + 0xC0), at);
    return !(glows && AT(uint32_t, glows + 0xC));
}
// The nearest button for a finger (or lever for a hand) that is there to be used. A locker's lever is to be seen from across a hall (viewer/glow.h, Cue), and the game
// lets it be used (1, 2) only from about 3 m: from farther off it is told all the same, unless it is known not to be of use: it was used (8), and with it all of
// them are done with; or she stood at it (1) and it was not (2). `off`: that is so.
int own_button(float at[3], float middle[3], int* off) {
    static uint8_t spent[USE_COUNT];
    static uint32_t of;
    const uint64_t uses = AT(uint64_t, USES), camera = eyes();
    *off = 0;
    if (!uses || !camera || !own_first_person() || own_paused()) return 0;
    if (of != loads) memset(spent, 0, sizeof spent), of = loads;
    for (int i = 0; i < USE_COUNT; i++) {
        const uint8_t is = AT(uint8_t, use_at(i) + 0xA6);
        if (!(is & 4) || !is_locker(use_at(i))) spent[i] = 0;
        else if (is & 8 && spent[i] != 2) { for (int k = 0; k < USE_COUNT; k++) if (AT(uint8_t, use_at(k) + 0xA6) & 4 && is_locker(use_at(k))) spent[k] = 1; spent[i] = 2; }
        else if (!(is & 8) && (is & 3) == 3) spent[i] = 0;
        else if (!(is & 8) && (is & 3) == 1) spent[i] = 1;
    }
    float least = 20;
    int which = 0;
    for (int i = 0; i < USE_COUNT; i++) {
        const uint64_t one = use_at(i);
        const uint8_t is = AT(uint8_t, one + 0xA6);
        const int now = (is & 0x47) == 7;
        if (!by_touch(one) || !(now || ((is & 0x4C) == 4 && is_locker(one) && !spent[i]))) continue;
        const float far = apart((const float*)(uintptr_t)(one + 0x40), (const float*)(uintptr_t)(camera + 0xC0));
        if ((now && far > 6) || (*off ? !now && far >= least : which && (!now || far >= least)) || far >= 20) continue; // (what can be used now goes before all that cannot)
        least = far, which = i + 1, *off = !now, memcpy(at, (const void*)(uintptr_t)(one + 0x40), 12), memcpy(middle, (const void*)(uintptr_t)(one + 0x4C), 12);
    }
    return which;
}
void own_pickups(LivePickup to[LIVE_PICKUPS]) {
    const uint64_t uses = AT(uint64_t, USES), camera = eyes();
    float far[LIVE_PICKUPS];
    int count = 0;
    memset(to, 0, sizeof(LivePickup) * LIVE_PICKUPS);
    if (!uses || !camera || !own_first_person() || own_paused()) return;
    for (int i = 0; i < USE_COUNT; i++) {
        const uint64_t one = use_at(i);
        if ((AT(uint8_t, one + 0xA6) & 0x47) != 7 || !is_pickup(one)) continue;
        const float away = apart((const float*)(uintptr_t)(one + 0x40), (const float*)(uintptr_t)(camera + 0xC0));
        if (away > 8 || (count == LIVE_PICKUPS && away >= far[count - 1])) continue; // (they call from there)
        int k = count < LIVE_PICKUPS ? count++ : count - 1;
        for (; k > 0 && far[k - 1] > away; k--) far[k] = far[k - 1], to[k] = to[k - 1];
        far[k] = away, to[k].number = (uint32_t)i + 1, memcpy(to[k].at, (const void*)(uintptr_t)(one + 0x40), 12);
    }
}
// The room around her, for her ears (quest_room.c): six of the game's rays at a time, one each way. It takes a ray (0xc91d00), casts it with its own and has
// the answer some frames later (0xc8c000: 1, not yet; 0xc8c140 fetches it, 0xc8bfc0 lets go of it). They are those it asks for what a floor is made of
// with (layer 0x16, COL_MATERIAL_TEST: what stands still). Each time they go a little askew, another way: one alone meets a pipe, or a door's gap.
// Six times a second: they are cast on the game's busiest thread.
typedef struct { _Alignas(16) float from[4], to[4]; int kind; float wide; int queue, layer; uint64_t but; int how, pad; uint64_t file; int line; float when; } Ray;
_Static_assert(sizeof(Ray) == 0x50, "a ray");
typedef struct { _Alignas(16) float at[4], along[4], more[8]; uint64_t what; uint8_t is, pad[3]; int thing, other; float part; int kind, layer; } Met;
_Static_assert(sizeof(Met) == 0x60 && __builtin_offsetof(Met, part) == 0x54, "what it met");
static void (*walls)(const float far[6]);
static int (*walls_wanted)(void);
static uint64_t (*game_call)(uint64_t, uint64_t, uint64_t, uint64_t);
void own_walls(void (*to)(const float far[6]), int (*wanted)(void), uint64_t (*call)(uint64_t, uint64_t, uint64_t, uint64_t)) { walls = to, walls_wanted = wanted, game_call = call; }
static void look_around(const float* eye, double now) {
    enum { SEND = 0xc91d00, HOW = 0xc8c000, FETCH = 0xc8c140, LET_GO = 0xc8bfc0, CLOCK = 0x40254a0 };
    static const float kReach = 32;
    static uint32_t rays[6] = {0xffffff, 0xffffff, 0xffffff, 0xffffff, 0xffffff, 0xffffff};
    static int sent, waited;
    static unsigned times;
    static double next;
    if (sent) {
        for (int i = 0; i < 6; i++) if ((uint32_t)game_call(HOW, (uint64_t)(uintptr_t)&rays[i], 0, 0) == 1 && ++waited < 360) return;
        float far[6];
        int any = 0;
        for (int i = 0; i < 6; i++) {
            Met met = {.is = 1, .thing = -1, .other = -1, .part = 1};
            const int got = game_call(FETCH, (uint64_t)(uintptr_t)&rays[i], (uint64_t)(uintptr_t)&met, 0) & 0xff;
            far[i] = got && met.kind && met.part < 1 ? fmaxf(met.part * kReach, .05f) : 0, any |= got;
            game_call(LET_GO, (uint64_t)(uintptr_t)&rays[i], 0, 0);
        }
        sent = 0;
        if (any) walls(far);
        return;
    }
    if (now < next || !walls_wanted()) return;
    next = now + 1 / 6.;
    const float askew = (float)((int)(times++ % 5) - 2) * .12f, c = cosf(askew), s = sinf(askew);
    const float ways[6][3] = {{c, 0, s}, {-c, 0, -s}, {s * .7f, c, s * .7f}, {s * .7f, -c, -s * .7f}, {-s, 0, c}, {s, 0, -c}};
    for (int i = 0; i < 6; i++) {
        Ray r = {.queue = 2, .layer = 0x16, .how = 1, .when = (float)AT(double, CLOCK)};
        for (int k = 0; k < 3; k++) r.from[k] = eye[k], r.to[k] = eye[k] + ways[i][k] * kReach;
        static const char here[] = "own_view.c";
        r.file = (uint64_t)(uintptr_t)here;
        game_call(SEND, (uint64_t)(uintptr_t)&rays[i], (uint64_t)(uintptr_t)&r, 0);
    }
    sent = 1, waited = 0;
}
void own_uses(void) {
    const LiveHead h = now_given();
    const uint64_t uses = AT(uint64_t, USES), camera = eyes();
    const double t = clock_now();
    if (walls && camera && own_player()) look_around((const float*)(uintptr_t)(camera + 0xC0), t);
    hiding = 0;
    static int reach = -1; // ISO_REACH=1, for tests: what a hand touches can be used from anywhere
    if (reach < 0) reach = getenv("ISO_REACH") != NULL;
    if (reach && uses) for (int i = 0; i < USE_COUNT; i++) if (AT(uint8_t, use_at(i) + 0xA6) & 4 && apart((const float*)(uintptr_t)(use_at(i) + 0x40), h.touch) < .5f) AT(uint8_t, use_at(i) + 0xA6) |= 3;
    terminal_press(&h);
    carried_step(&h);
    terminal_step(&h, camera && own_first_person() && !own_paused() ? (const float*)(uintptr_t)(camera + 0xC0) : NULL);
    if (!uses || !camera || !h.on || !h.points || !own_first_person() || own_paused()) { chosen = asked = -1; return; }
    const float* const eye = (const float*)(uintptr_t)(camera + 0xC0);
    int best = -1;
    float least = 1e9f;
    for (int i = 0; i < USE_COUNT; i++) {
        const uint8_t is = AT(uint8_t, use_at(i) + 0xA6);
        kept[i] = is & 4 ? is & 3 : 0;
        if ((is & 0x47) != 7 || by_touch(use_at(i)) || is_open_vent(use_at(i)) /* (walked into) */ || (h.ladders && is_ladder(use_at(i))) || by_hand(&h, use_at(i), i)) continue;
        float at[3];
        place_of(use_at(i), eye, at);
        const int takes_card = h.card && apart(at, h.slot) < .9f && at[1] > h.slot[1]; // (what is below it is a cupboard)
        float off;
        if (h.card == 2) off = takes_card ? apart(at, h.slot) : -1;
        else if (takes_card || apart(at, eye) > 3 || t - missed[i] < kMissed) off = -1;
        else off = off_line(&h, at);
        if (off < 0) continue;
        if (i == asked) off *= .7f; // (not to and fro between two)
        else if (chosen >= 0 && (AT(uint8_t, use_at(chosen) + 0xA6) & 0x47) == 7 && apart(at, (const float*)(uintptr_t)(use_at(chosen) + 0x40)) < .15f) continue; // (some are there twice)
        if (off < least) least = off, best = i;
    }
    if (best != asked) asked = best, chosen = -1, turn = 0, since = last = t;
    hiding = 1;
    for (int i = 0; i < USE_COUNT; i++) if (kept[i] && i != asked) AT(uint8_t, use_at(i) + 0xA6) &= (uint8_t)~3;
    if (asked < 0) return;
    const uint64_t one = use_at(asked);
    ray_kept = AT(uint8_t, uses + 0x2C098), far_kept = AT(float, one + 0x9C), glow_kept = AT(uint8_t, one + 0xA7) & 0x10;
    memcpy(along_kept, (const void*)(uintptr_t)(camera + 0xD0), 12);
    AT(float, one + 0x9C) = 100; // (it glows wherever she looks)
    if (h.card == 2) AT(uint8_t, uses + 0x2C098) = 1, chosen = asked; // (what the card is in needs no looking for)
    AT(uint8_t, one + 0xA7) = (uint8_t)((AT(uint8_t, one + 0xA7) & ~0x10) | (chosen == asked ? 0x10 : 0)); // (what can be searched, too, which the game does not have glow)
    // To its icon, its thing's middle, or where at it the hand points.
    float to[3];
    if (turn == 1 && !is_vent(one)) memcpy(to, (const void*)(uintptr_t)(one + 0x4C), 12);
    else place_of(one, eye, to);
    if (turn == 2) { const float far = apart(to, h.hand); for (int k = 0; k < 3; k++) to[k] = h.hand[k] + h.along[k] * far; }
    const float far = apart(to, eye);
    if (far > .01f) for (int k = 0; k < 3; k++) AT(float, camera + 0xD0 + 4 * (uint64_t)k) = (to[k] - eye[k]) / far;
}
void own_uses_after(void) {
    const uint64_t uses = AT(uint64_t, USES);
    if (!hiding || !uses) return;
    hiding = 0;
    for (int i = 0; i < USE_COUNT; i++) if (kept[i] && i != asked && (AT(uint8_t, use_at(i) + 0xA6) & 4)) AT(uint8_t, use_at(i) + 0xA6) |= kept[i];
    if (asked < 0) return;
    const uint64_t one = use_at(asked);
    memcpy((void*)(uintptr_t)(eyes() + 0xD0), along_kept, 12);
    AT(float, one + 0x9C) = far_kept, AT(uint8_t, one + 0xA7) = (uint8_t)((AT(uint8_t, one + 0xA7) & ~0x10) | glow_kept);
    const int without = AT(uint8_t, uses + 0x2C098) != ray_kept;
    AT(uint8_t, uses + 0x2C098) = ray_kept;
    if (without) return;
    const double t = clock_now();
    if (AT(int32_t, uses + 0x2C088) == asked) { chosen = asked, since = last = t; return; }
    if (t - last > kKeeps) chosen = -1;
    if (t - since > kTurn) turn = (turn + 1) % 3, since = t;
    if (t - last > 3 * kTurn + kKeeps) missed[asked] = t, asked = chosen = -1; // (behind something, or too far)
}
