// What the menu does for a level begun anew (the game's 0xcbfb40), without the menu: what was reached so far is forgotten, the level queued, and the queue told to go.
// A level by itself begins at its first checkpoint, most of them as a mission that is not theirs; its developers' starts (its "debug checkpoints") say which mission
// it is and where she comes in, and then begin as the game does. The game would save there: so the saves are left alone, and a copy of them is used until the app ends.
#include "jump.h"
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#define AT(type, address) (*(type*)(uintptr_t)(address))
#define P(x) ((uint64_t)(uintptr_t)(x))
enum { GAME = 0x4024F60, STATE = 0x477A260, LOADING = 0x40885E0,
       LOADING_FOR = 0xCBF400, LEVEL_BY_NAME = 0xBAEEF0, ANEW = 0xC24920, QUEUE = 0xBADD00, GO = 0xBADF50, STARTS = 0x1508850, START_NAME = 0x1508860, START_AT = 0x1508A00 };
static uint64_t (*call)(uint64_t, const uint64_t[8]);
static int (*saves_aside)(void);
static uint64_t run(uint64_t to, uint64_t a, uint64_t b) { return call(to, (const uint64_t[8]){a, b}); }
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static char level[64], start[64], pending[64];
static int asked;

void jump_begin(uint64_t (*how)(uint64_t, const uint64_t[8]), int (*aside)(void)) { call = how, saves_aside = aside; }
void game_jump(const char* to, const char* at) {
    pthread_mutex_lock(&lock);
    snprintf(level, sizeof level, "%s", to), snprintf(start, sizeof start, "%s", at), asked = 1;
    pthread_mutex_unlock(&lock);
}
// The starts come with the level, once it has begun at its first checkpoint: then one is chosen, as the game's own menu for them does, and in its next step it goes there.
static void jump_start(void) {
    const uint64_t state = AT(uint64_t, STATE);
    if (!pending[0] || !state) return;
    const uint32_t count = (uint32_t)run(STARTS, state, 0);
    if (!count) return; // (the level is not there yet)
    for (uint32_t i = 0; i < count; i++) {
        const char* const name = (const char*)(uintptr_t)run(START_NAME, state, i);
        if (!name || strcasecmp(name, pending)) continue;
        run(START_AT, state, i), printf("jump: begins at %s\n", name), pending[0] = 0;
        return;
    }
    printf("jump: of %u starts none is %s\n", count, pending), pending[0] = 0;
}
void jump_frame(void) {
    static char to[64]; // (the game may keep the name)
    pthread_mutex_lock(&lock);
    const int now = asked && call && AT(uint64_t, GAME);
    if (now) asked = 0, memcpy(to, level, sizeof to), memcpy(pending, start, sizeof pending);
    pthread_mutex_unlock(&lock);
    if (!now) { jump_start(); return; }
    const uint64_t game = AT(uint64_t, GAME), levels = AT(uint64_t, game + 0x78), one = levels ? run(LEVEL_BY_NAME, levels, P(to)) : 0;
    if (!one || !AT(uint64_t, game + 0x90)) { pending[0] = 0, printf("jump: there is no %s\n", to); return; }
    if (!saves_aside || !saves_aside()) { pending[0] = 0, printf("jump: the saves could not be copied, so nothing is done\n"); return; }
    printf("jump: %s, %s\n", to, pending);
    if (AT(uint64_t, LOADING)) run(LOADING_FOR, AT(uint64_t, LOADING), P(to));
    run(ANEW, AT(uint64_t, game + 0x90), 0), run(QUEUE, levels, one), run(GO, levels, 0);
}
