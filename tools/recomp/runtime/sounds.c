// As the game's own menus and tools play theirs (0xca36e0, with the event's name): at the ears, which is right for what is at arm's length. An event that the
// level does not know is not played.
#include "sounds.h"
#include <pthread.h>

enum { PLAY = 0xCA36E0, SOUNDS = 0x4099EA0, MOST = 8 };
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
void sounds_frame(void) {
    const char* now[MOST];
    pthread_mutex_lock(&lock);
    const int many = count;
    for (int i = 0; i < many; i++) now[i] = asked[i];
    count = 0;
    pthread_mutex_unlock(&lock);
    if (call && *(const uint64_t*)(uintptr_t)SOUNDS) for (int i = 0; i < many; i++) call(PLAY, (const uint64_t[8]){(uint64_t)(uintptr_t)now[i]});
}
