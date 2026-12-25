// The game turns the player with a stick that speeds up as it is held, tilts her head with it, and walks her by her animation:
// slow to start and stop, swaying as she goes. In a headset the head looks by itself, and a walk is steady from its first
// frame to its last. So the game is told where she looks, for what she aims at and touches, and her step is made here.
#include "own_view.h"
#include <math.h>
#include <pthread.h>
#include <string.h>
#include <time.h>

enum { GAME = 0x4024F60, STATE = 0x4024F40, FOLLOW = 0x2412070, STANDING = 0x10, WALKING = 0x2E };
#define AT(type, address) (*(type*)(uintptr_t)(address))

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t came = PTHREAD_COND_INITIALIZER;
static LiveHead given;
static int news;
void game_head(const LiveHead* head) {
    pthread_mutex_lock(&lock);
    given = *head, news = 1;
    pthread_cond_signal(&came);
    pthread_mutex_unlock(&lock);
}
// The game begins a frame as the headset has something new to say, so that it is acted on at once and shown in the headset's
// next frame. Without a headset that speaks (it is off, or a level loads) the game goes on by itself, slower.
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
    clock_goes(h.clock);
    if (h.on && own_first_person() && !own_paused()) look(&h, own_player());
}

static double moved[2], before[2]; // of LiveHead::went: with this step and without it
void own_went(double out[2]) { out[0] = before[0], out[1] = before[1]; } // (the physics takes a step only after the frame is drawn)

// She goes just as far as the eyes went since her last step, as the headset has shown it already: nothing is left to make up
// for when they stop. Walls, doors and floors are the game's as ever.
void own_view_step(void) {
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
    const float its = AT(float, doing + 0x60);
    if (what == WALKING && its > .1f && its < 12) pace = its;
    const int far = by[0] * by[0] + by[1] * by[1] > 1; // (a metre in one step: not walked)
    const float x = far ? 0 : by[0], z = far ? 0 : by[1];
    if (AT(uint8_t, player + 0x268)) { // moved by a step in her own space
        const float s = sinf(AT(float, player + 0x174)), c = cosf(AT(float, player + 0x174));
        AT(float, player + 0x830) = c * x - s * z;
        AT(float, player + 0x838) = s * x + c * z;
    } else { // by the animation: its speed over the world is left out (what it says of up and down is not), and how far added
        AT(float, player + 0x80) = AT(float, player + 0x88) = 0;
        AT(float, doing + 0x40) = x, AT(float, doing + 0x48) = z;
        if (!(AT(uint8_t, doing + 0x30) & 0x20)) AT(float, doing + 0x44) = 0;
        AT(uint8_t, doing + 0x30) = (uint8_t)((AT(uint8_t, doing + 0x30) & ~0x40) | 0x20);
    }
}
