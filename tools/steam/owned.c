// owned <the game's libsteam_api.so> <record>: asks the player's own Steam, which must be running and signed in, whether
// the account owns Alien: Isolation and which of its DLC is installed, and writes that down for the port, which runs where
// there is no Steam (standin.c). Nothing about the account itself is written. Not owned: no record, and an old one goes.
#include <dlfcn.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { APP = 214490 };
// ISteamApps (STEAMAPPS_INTERFACE_VERSION007), by place in its table
enum { SUBSCRIBED = 0, LANGUAGE = 4, DLC_INSTALLED = 7, FREE_WEEKEND = 9, DLC_COUNT = 10, DLC_DATA = 11 };
#define CALL(type, slot, ...) ((type)(*(void***)apps)[slot])(apps, ##__VA_ARGS__)

int main(int argc, char** argv) {
    if (argc != 3) return fprintf(stderr, "owned <libsteam_api.so> <record>\n"), 2;
    char id[16];
    snprintf(id, sizeof id, "%d", APP);
    setenv("SteamAppId", id, 1), setenv("SteamGameId", id, 1);
    void* lib = dlopen(argv[1], RTLD_NOW);
    if (!lib) return fprintf(stderr, "%s\n", dlerror()), 2;
    bool (*init)(void) = (bool (*)(void))dlsym(lib, "SteamAPI_Init");
    void (*shutdown)(void) = (void (*)(void))dlsym(lib, "SteamAPI_Shutdown");
    void* (*get)(void) = (void* (*)(void))dlsym(lib, "SteamApps");
    if (!init || !shutdown || !get) return fprintf(stderr, "not Steam's library\n"), 2;
    if (!init()) return fprintf(stderr, "Steam did not answer: it must be running and signed in\n"), 2;
    void* apps = get();
    if (!apps) return shutdown(), fprintf(stderr, "Steam gave no answer about its apps\n"), 2;
    typedef bool (*Yes)(void*);
    if (!CALL(Yes, SUBSCRIBED) || CALL(Yes, FREE_WEEKEND)) {
        remove(argv[2]);
        shutdown();
        return fprintf(stderr, "this account does not own the game\n"), 1;
    }
    FILE* f = fopen(argv[2], "w");
    if (!f) return shutdown(), perror(argv[2]), 2;
    const char* language = CALL(const char* (*)(void*), LANGUAGE);
    fprintf(f, "app %d\nlanguage %s\n", APP, language && *language ? language : "english");
    const int count = CALL(int (*)(void*), DLC_COUNT);
    for (int i = 0; i < count; i++) {
        uint32_t dlc = 0;
        bool available = false;
        char name[256] = "";
        if (!CALL(bool (*)(void*, int, uint32_t*, bool*, char*, int), DLC_DATA, i, &dlc, &available, name, (int)sizeof name)) continue;
        const bool has = CALL(bool (*)(void*, uint32_t), DLC_INSTALLED, dlc);
        printf("%s %u %s\n", has ? "has " : "not ", dlc, name);
        if (has) fprintf(f, "dlc %u\n", dlc);
    }
    const bool wrote = !ferror(f) & !fclose(f);
    shutdown();
    return wrote ? puts("owned"), 0 : (perror(argv[2]), 2);
}
