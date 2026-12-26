// The stand-in for Steam's library, through its tables as the game calls them: test_standin <libsteam_api.so> <an empty folder>
#include <dlfcn.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int wrong;
#define CHECK(x) do { if (!(x)) printf("WRONG, line %d: %s\n", __LINE__, #x), wrong++; } while (0)
#define SLOT(o, n, type) ((type)(*(void***)(o))[n])
int main(int argc, char** argv) {
    if (argc != 3) return 2;
    char record[4096], saves[4096], odd[8192];
    snprintf(record, sizeof record, "%s/owned.txt", argv[2]), snprintf(saves, sizeof saves, "%s/saves", argv[2]);
    FILE* f = fopen(record, "w");
    fputs("app 214490\nlanguage french\ndlc 5\n", f), fclose(f);
    setenv("ISO_OWNED", record, 1), setenv("ISO_SAVES", saves, 1);
    void* lib = dlopen(argv[1], RTLD_NOW);
    if (!lib) return puts(dlerror()), 2;
    CHECK(((bool (*)(void))dlsym(lib, "SteamAPI_Init"))());
    void* apps = ((void* (*)(void))dlsym(lib, "SteamApps"))(), *s = ((void* (*)(void))dlsym(lib, "SteamRemoteStorage"))();
    typedef bool (*Has)(void*, uint32_t);
    CHECK(SLOT(apps, 6, Has)(apps, 214490) && !SLOT(apps, 6, Has)(apps, 9) && SLOT(apps, 7, Has)(apps, 5) && !SLOT(apps, 7, Has)(apps, 6));
    CHECK(!strcmp(SLOT(apps, 4, const char* (*)(void*))(apps), "french"));
    typedef bool (*Write)(void*, const char*, const void*, int32_t);
    typedef int32_t (*Read)(void*, const char*, void*, int32_t);
    typedef bool (*Name)(void*, const char*);
    char back[16] = "";
    int32_t size = -1;
    CHECK(SLOT(s, 15, int32_t (*)(void*))(s) == 0 && !SLOT(s, 10, Name)(s, "a") && SLOT(s, 1, Read)(s, "a", back, 16) == 0);
    CHECK(SLOT(s, 0, Write)(s, "b/../../%x", "hello", 5) && SLOT(s, 0, Write)(s, "a", "\0\1\2", 3) && SLOT(s, 0, Write)(s, "a", "\3\4", 2));
    CHECK(SLOT(s, 15, int32_t (*)(void*))(s) == 2 && SLOT(s, 12, int32_t (*)(void*, const char*))(s, "a") == 2);
    CHECK(SLOT(s, 1, Read)(s, "a", back, 16) == 2 && back[0] == 3 && back[1] == 4 && SLOT(s, 1, Read)(s, "b/../../%x", back, 4) == 4 && !memcmp(back, "hell", 4));
    CHECK(!strcmp(SLOT(s, 16, const char* (*)(void*, int, int32_t*))(s, 1, &size), "b/../../%x") && size == 5);
    CHECK(!*SLOT(s, 16, const char* (*)(void*, int, int32_t*))(s, 2, &size) && size == 0);
    snprintf(odd, sizeof odd, "%s/b%%2F..%%2F..%%2F%%25x", saves); // (inside the folder)
    CHECK((f = fopen(odd, "r")) != NULL);
    if (f) fclose(f);
    CHECK(SLOT(s, 3, Name)(s, "a") && !SLOT(s, 3, Name)(s, "a") && SLOT(s, 15, int32_t (*)(void*))(s) == 1 && !SLOT(s, 0, Write)(s, "", "x", 1));
    // A jump to another level (standin_saves_aside): the saves are all there, and what is written then does not reach them.
    char aside[8192];
    CHECK(SLOT(s, 0, Write)(s, "a", "real", 4) && ((int (*)(void))dlsym(lib, "standin_saves_aside"))() == 1);
    CHECK(SLOT(s, 15, int32_t (*)(void*))(s) == 2 && SLOT(s, 1, Read)(s, "a", back, 16) == 4 && !memcmp(back, "real", 4));
    CHECK(SLOT(s, 0, Write)(s, "a", "jumped", 6) && SLOT(s, 3, Name)(s, "b/../../%x") && ((int (*)(void))dlsym(lib, "standin_saves_aside"))() == 1 && SLOT(s, 12, int32_t (*)(void*, const char*))(s, "a") == 6);
    snprintf(aside, sizeof aside, "%s/a", saves);
    CHECK((f = fopen(aside, "r")) != NULL && fread(back, 1, 16, f) == 4 && !memcmp(back, "real", 4));
    if (f) fclose(f);
    CHECK((f = fopen(odd, "r")) != NULL);
    if (f) fclose(f);
    return puts(wrong ? "stand-in: wrong" : "stand-in: all right"), wrong != 0;
}
