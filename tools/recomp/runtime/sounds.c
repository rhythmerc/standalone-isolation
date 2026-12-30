// As the game's own menus and tools play theirs (0xca36e0, with the event's name): at the ears, which is right for what is at arm's length. An event that the
// level does not know is not played.
#include "sounds.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

// (ON_EVENT is Wwise's own: for all that an event has begun, by its number. Its other one, 0x1BEFF90, which goes to another place in a recording, is no use: it is
// 0.8 s until that is heard, and then the recording may not end when told to.)
enum { PLAY = 0xCA36E0, SOUNDS = 0x4099EA0, PLAYS = 0x478F750, MOST = 8, ON_EVENT = 0x1BEFC30, STOP = 0, FADE = 350, EVENLY = 4 };
static uint64_t (*call)(uint64_t, const uint64_t[8]);
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static const char* asked[MOST];
static int count;

void sounds_begin(uint64_t (*how)(uint64_t, const uint64_t[8])) { call = how; }
void game_sound(const char* event) {
    pthread_mutex_lock(&lock);
    if (event && count < MOST) asked[count++] = event;
    pthread_mutex_unlock(&lock);
}
// An event's number: 32 bits of FNV over its name in small letters.
static uint64_t number(const char* name, size_t length) {
    uint32_t n = 2166136261u;
    for (size_t i = 0; i < length; i++) n = n * 16777619u ^ (uint8_t)(name[i] >= 'A' && name[i] <= 'Z' ? name[i] + 32 : name[i]);
    return n;
}
static void one(const char* what) {
    if (*what == '-') {
        const char* const at = strchr(++what, '@');
        call(ON_EVENT, (const uint64_t[8]){number(what, at ? (size_t)(at - what) : strlen(what)), STOP, ~0ull, at ? (uint64_t)atoi(at + 1) : FADE, EVENLY, 0});
    }
    else call(PLAY, (const uint64_t[8]){(uint64_t)(uintptr_t)what});
}
// ISO_SOUNDS=1: the number of each event as it begins to play, for finding what a scene is heard by. (Wwise's list of
// what plays: 31 chains, an event's number at +0x14, what it plays at +0x18, its own number at +0x38, the next at +0x58. It is not locked here: for tests.)
static void tell(void) {
    static int tells = -1;
    static uint32_t last;
    if (tells < 0) tells = getenv("ISO_SOUNDS") != NULL;
    const uint64_t list = tells ? *(const uint64_t*)(uintptr_t)PLAYS : 0;
    if (!list) return;
    uint32_t newest = last;
    for (int i = 0; i < 31; i++)
        for (uint64_t one = *(const uint64_t*)(uintptr_t)(list + 8 * (uint64_t)i); one > 0x10000 && !(one >> 47); one = *(const uint64_t*)(uintptr_t)(one + 0x58)) {
            const uint32_t own = *(const uint32_t*)(uintptr_t)(one + 0x38);
            if (own > last) printf("sounds: %u begins %u at %llx\n", own, *(const uint32_t*)(uintptr_t)(one + 0x14), (unsigned long long)*(const uint64_t*)(uintptr_t)(one + 0x18));
            if (own > newest) newest = own;
        }
    last = newest;
}
// The Torrens' medical bed makes no sound in the epilogue, in the game itself: its script plays it there as well, but only the first mission's loads the bank it
// is in. So as the game opens a bank that only the epilogue loads, this one is loaded too, once and by the game's own functions; it goes with the level, as all do.
enum { BANKS = 0xC8, FIND = 0x12D3DD0, LOAD = 0x12D4430 };
static int epilogue;
void sounds_file(const char* name) { if (!strcasecmp(name, "dialogue_m3401.bnk")) __atomic_store_n(&epilogue, 1, __ATOMIC_RELEASE); }
static void bed(void) {
    const uint64_t banks = *(const uint64_t*)(uintptr_t)(*(const uint64_t*)(uintptr_t)SOUNDS + BANKS);
    uint64_t bank = 0;
    if (banks) call(FIND, (const uint64_t[8]){banks, number("M01_Torrens", 11), (uint64_t)(uintptr_t)&bank});
    printf("sounds: the epilogue: the bed's are %s\n", bank ? "loaded too" : "not here");
    if (bank) call(LOAD, (const uint64_t[8]){banks, bank, 0, 0, 0xFFFFFFFF});
}
void sounds_frame(void) {
    tell();
    if (call && *(const uint64_t*)(uintptr_t)SOUNDS && __atomic_exchange_n(&epilogue, 0, __ATOMIC_ACQUIRE)) bed();
    const char* now[MOST];
    pthread_mutex_lock(&lock);
    const int many = count;
    for (int i = 0; i < many; i++) now[i] = asked[i];
    count = 0;
    pthread_mutex_unlock(&lock);
    if (call && *(const uint64_t*)(uintptr_t)SOUNDS) for (int i = 0; i < many; i++) one(now[i]);
}
