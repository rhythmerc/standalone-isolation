// The game turns the player with a stick that speeds up as it is held, tilts his head with it, and walks him by his animation:
// slow to start and stop, swaying as he goes. In a headset the head looks by itself, and a walk is steady from its first
// frame to its last. So the game is told where he looks, for what he aims at and touches, and his step is made here.
#include "own_view.h"
#include <math.h>
#include <pthread.h>
#include <string.h>

enum { GAME = 0x4024F60, STATE = 0x4024F40, FRAME_TIME = 0x40254C8, FOLLOW = 0x2412070, STANDING = 0x10, WALKING = 0x2E };
#define AT(type, address) (*(type*)(uintptr_t)(address))

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static LiveHead given;
void game_head(const LiveHead* head) {
    pthread_mutex_lock(&lock);
    given = *head;
    pthread_mutex_unlock(&lock);
}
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
static uint64_t follow_camera(void) { // the one that looks out of his eyes, when it is the one in use
    const uint64_t game = AT(uint64_t, GAME), cameras = game ? AT(uint64_t, game + 0xB0) : 0;
    const uint64_t follow = cameras ? AT(uint64_t, cameras + 0x350) : 0;
    return follow && AT(uint64_t, cameras + 0x348) == follow ? follow : 0;
}
int own_first_person(void) { return own_player() && follow_camera(); }
int own_paused(void) {
    const uint64_t state = AT(uint64_t, STATE);
    return state && (AT(uint32_t, state + 4) & 0x179FF);
}

static float pace = 2.4f; // the game's own for how he walks, crouches or runs (it is 0 as he stands)
float own_pace(void) { return pace; }

static void look(const LiveHead* h, uint64_t player) {
    AT(float, player + 0x174) = AT(float, player + 0x178) = remainderf(h->yaw, 6.2831853f);
    const uint64_t follow = follow_camera();
    for (uint32_t i = 0; i < AT(uint32_t, follow + 0x108) && i < 16; i++) {
        const uint64_t behavior = AT(uint64_t, follow + 0x80 + 8 * (uint64_t)i);
        if (!behavior || AT(uint64_t, behavior) != FOLLOW) continue;
        const float down = fminf(fmaxf(-h->pitch / 1.5707963f, -.9f), .9f); // (its own unit: 1 is straight down)
        AT(float, behavior + 0x22C) = AT(float, behavior + 0x234) = down;
        AT(float, behavior + 0x238) = AT(float, behavior + 0x23C) = remainderf(h->yaw, 6.2831853f); // (as he walks, his heading is taken from here)
    }
}
void own_view_look(void) {
    const LiveHead h = now_given();
    if (h.on && own_first_person() && !own_paused()) look(&h, own_player());
}

void own_view_step(void) {
    const LiveHead h = now_given();
    if (!h.on || !own_first_person() || own_paused()) return;
    const uint64_t player = own_player(), doing = AT(uint64_t, player + 0x380);
    look(&h, player);
    if (!doing) return;
    // What he does: only a plain stand or walk is ours. Climbing, vaulting and the like stay the animation's.
    const uint8_t what = AT(uint8_t, doing + 0x32);
    if (what != STANDING && what != WALKING) return;
    const float its = AT(float, doing + 0x60);
    if (what == WALKING && its > .1f && its < 12) pace = its;
    const float step = pace * (float)AT(double, FRAME_TIME);
    AT(float, player + 0x830) = h.walk[0] * step;
    AT(float, player + 0x838) = h.walk[1] * step;
}
