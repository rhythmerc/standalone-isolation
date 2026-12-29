// What the menu does for a level begun anew (the game's 0xcbfb40), without the menu: what was reached so far is forgotten, the level queued, and the queue told to go.
// A level by itself begins at its first checkpoint, most of them as a mission that is not theirs; its developers' starts (its "debug checkpoints") say which mission
// it is and where she comes in, and then begin as the game does. The game would save there: so the saves are left alone, and a copy of them is used until the app ends.
#include "jump.h"
#include "terminal.h"
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#define AT(type, address) (*(type*)(uintptr_t)(address))
#define P(x) ((uint64_t)(uintptr_t)(x))
enum { GAME = 0x4024F60, STATE = 0x477A260, LOADING = 0x40885E0,
       LOADING_FOR = 0xCBF400, LEVEL_BY_NAME = 0xBAEEF0, ANEW = 0xC24920, QUEUE = 0xBADD00, GO = 0xBADF50, STARTS = 0x1508850, START_NAME = 0x1508860, START_AT = 0x1508A00,
       REFUSED = 0x453A610, LOADED = 0x4782F10, LOADED_WHICH = 0x2BC8, NAME_SIZE = 0x46 };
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
    printf("jump: of %u starts none is %s:", count, pending), pending[0] = 0;
    for (uint32_t i = 0; i < count; i++) { const char* const name = (const char*)(uintptr_t)run(START_NAME, state, i); printf(" %s", name ? name : "?"); }
    printf("\n");
}
void jump_frame(void) {
    static char to[64]; // (the game may keep the name)
    pthread_mutex_lock(&lock);
    const int now = asked && call && AT(uint64_t, GAME);
    const int plain = start[0] == '!'; // (what is used is left as the game has it there)
    if (now) asked = 0, memcpy(to, level, sizeof to), snprintf(pending, sizeof pending, "%s", start + plain);
    const int here = now && !strcmp(to, "Production\\"); // (no level: another start of the one that is there, without loading it: all in it as it was)
    if (now && !here) terminal_vanilla(plain);
    pthread_mutex_unlock(&lock);
    if (!now) { jump_start(); return; }
    if (here) {
        if (!saves_aside || !saves_aside()) pending[0] = 0;
        printf("jump: again from %s\n", pending), jump_start();
        return;
    }
    const uint64_t game = AT(uint64_t, GAME), levels = AT(uint64_t, game + 0x78), one = levels ? run(LEVEL_BY_NAME, levels, P(to)) : 0;
    if (!one || !AT(uint64_t, game + 0x90)) { pending[0] = 0, printf("jump: there is no %s\n", to); return; }
    if (!saves_aside || !saves_aside()) { pending[0] = 0, printf("jump: the saves could not be copied, so nothing is done\n"); return; }
    printf("jump: %s, %s\n", to, pending);
    if (AT(uint64_t, LOADING)) run(LOADING_FOR, AT(uint64_t, LOADING), P(to));
    run(ANEW, AT(uint64_t, game + 0x90), 0), run(QUEUE, levels, one), run(GO, levels, 0);
}

// The game compares a level's models_level.bin with those it came with, and ends if it is none of them. The dev room is made on the player's machine
// (tools/devroom), under a name of the game's list that has no level: for that one, what the comparison says is taken back. Every other level is held to it
// as ever, and so is the list it compares with. (lift.py, SEEN: only that comparison's two calls come by here.)
static uint8_t refused_before;
void jump_refuses(void) { refused_before = AT(uint8_t, REFUSED); }
void jump_refused(void) {
    const uint64_t* const all = AT(const uint64_t*, LOADED);
    const char* const name = all && *all ? (const char*)(uintptr_t)(*all + (uint64_t)AT(uint32_t, *all + LOADED_WHICH) * NAME_SIZE) : "";
    if (refused_before || strncasecmp(name, "Production\\BSP_Torens", NAME_SIZE)) return;
    AT(uint8_t, REFUSED) = 0, printf("jump: the dev room's models are not the game's own, and are taken\n");
}
