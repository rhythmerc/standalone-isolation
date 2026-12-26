// libsteam_api.so for where there is no Steam (the headset). It answers what the game asks from the record made by
// the PC's setup (tools/setup, from the player's own copy), by
// `iso_steam owned` (signed in to their own account) or by owned.c (with Steam running). Without a record it says that Steam is not there, and the game leaves by itself.
// It is offline: no friends, leaderboards or achievements, and what the game saves to the cloud is kept in a folder: ISO_SAVES,
// else <XDG_DATA_HOME, or ~/.local/share>/standalone-isolation/saves. Only the calls the game looks up are here.
// The record: ISO_OWNED, else owned.txt beside this library. ISO_STEAM_LOG=1 prints each call that has no answer here.
#define _GNU_SOURCE
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

enum { APP = 214490, SLOTS = 160 };
#define OUT __attribute__((visibility("default")))

static bool owned, looked, logs;
static char language[32] = "english";
static uint32_t dlc[64];
static int dlcs;

static void look(void) {
    if (looked) return;
    looked = true;
    logs = getenv("ISO_STEAM_LOG") != NULL;
    char path[4096];
    const char* given = getenv("ISO_OWNED");
    Dl_info me;
    if (given) snprintf(path, sizeof path, "%s", given);
    else {
        if (!dladdr((void*)look, &me) || !me.dli_fname) return;
        const char* slash = strrchr(me.dli_fname, '/');
        snprintf(path, sizeof path, "%.*sowned.txt", slash ? (int)(slash + 1 - me.dli_fname) : 0, me.dli_fname);
    }
    FILE* f = fopen(path, "r");
    if (!f) { fprintf(stderr, "steam stand-in: no record of ownership (%s)\n", path); return; }
    char line[128];
    while (fgets(line, sizeof line, f)) {
        unsigned n;
        if (sscanf(line, "app %u", &n) == 1) owned = n == APP;
        else if (sscanf(line, "dlc %u", &n) == 1 && dlcs < 64) dlc[dlcs++] = n;
        else sscanf(line, "language %31s", language);
    }
    fclose(f);
}

// Interfaces: a table of functions each. What is not answered returns 0 (no, nothing, none).
typedef struct { void* const* table; const char* name; } Interface;
static uint64_t none(const Interface* me, int slot) {
    if (logs) fprintf(stderr, "steam stand-in: %s, %d\n", me->name, slot);
    return 0;
}
#define N1(s) static uint64_t none_##s(const Interface* me) { return none(me, 0x##s); }
#define N16(h) N1(h##0) N1(h##1) N1(h##2) N1(h##3) N1(h##4) N1(h##5) N1(h##6) N1(h##7) N1(h##8) N1(h##9) N1(h##a) N1(h##b) N1(h##c) N1(h##d) N1(h##e) N1(h##f)
N16(0) N16(1) N16(2) N16(3) N16(4) N16(5) N16(6) N16(7) N16(8) N16(9)
#define T1(s) [0x##s] = (void*)none_##s
#define T16(h) T1(h##0), T1(h##1), T1(h##2), T1(h##3), T1(h##4), T1(h##5), T1(h##6), T1(h##7), T1(h##8), T1(h##9), T1(h##a), T1(h##b), T1(h##c), T1(h##d), T1(h##e), T1(h##f)
#define NONE T16(0), T16(1), T16(2), T16(3), T16(4), T16(5), T16(6), T16(7), T16(8), T16(9)

static bool yes(void* me) { (void)me; return true; }
static bool has_app(void* me, uint32_t app) { (void)me; if (app == APP) return true; for (int i = 0; i < dlcs; i++) if (dlc[i] == app) return true; return false; }
static bool has_dlc(void* me, uint32_t app) { return app != APP && has_app(me, app); }
static const char* spoken(void* me) { (void)me; return language; }
static uint32_t app_id(void* me) { (void)me; return APP; }
static const char* country(void* me) { (void)me; return "US"; }
static int one(void* me) { (void)me; return 1; }
static uint64_t player(void* me) { (void)me; return 0x0110000100000001ull; } // a made-up account: public, a person's, number 1
static const char* called(void* me) { (void)me; return "Player"; }
static const char* empty(void* me) { (void)me; return ""; }

// ISteamRemoteStorage (version 012): the game's saves, files in one folder.
static char own_saves[3000], jump_saves[3008]; // (the second: standin_saves_aside)
static const char* _Atomic saves = own_saves;
static void make_folders(char* path) {
    for (char* p = path + 1; *p; p++) if (*p == '/') { *p = 0; mkdir(path, 0700); *p = '/'; }
    mkdir(path, 0700);
}
static void find_saves(void) {
    const char* given = getenv("ISO_SAVES"), *data = getenv("XDG_DATA_HOME"), *home = getenv("HOME");
    if (given) snprintf(own_saves, sizeof own_saves, "%s", given);
    else if (data && *data) snprintf(own_saves, sizeof own_saves, "%s/standalone-isolation/saves", data);
    else snprintf(own_saves, sizeof own_saves, "%s/.local/share/standalone-isolation/saves", home ? home : ".");
    make_folders(own_saves);
}
// A name is one file in the folder: '/', '%', control characters and a first '.' are written as %XX.
static bool place(char path[4096], const char* name, const char* end) {
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, find_saves);
    if (!name || !*name || strlen(name) > 80) return false;
    int n = snprintf(path, 4096, "%s/", saves);
    for (const char* p = name; *p; p++)
        n += snprintf(path + n, 4096 - (size_t)n, *p == '/' || *p == '%' || (unsigned char)*p < 32 || (p == name && *p == '.') ? "%%%02X" : "%c", (unsigned char)*p);
    snprintf(path + n, 4096 - (size_t)n, "%s", end);
    return true;
}
// From now on a copy of the saves is used, made anew the first time, and they themselves are left as they are until the game is started again. 1: so it is.
static bool copy_file(const char* from, const char* to) {
    char some[65536];
    const int in = open(from, O_RDONLY | O_CLOEXEC), out = in < 0 ? -1 : open(to, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    ssize_t n = -1;
    if (out >= 0) while ((n = read(in, some, sizeof some)) > 0) if (write(out, some, (size_t)n) != n) { n = -1; break; }
    if (in >= 0) close(in);
    return out >= 0 && close(out) == 0 && n == 0;
}
static int a_save(const struct dirent* e);
OUT int standin_saves_aside(void) {
    static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    char from[4096], to[4096];
    if (!place(from, "x", "")) return 0;
    pthread_mutex_lock(&lock);
    int good = saves == jump_saves;
    if (!good) {
        snprintf(jump_saves, sizeof jump_saves, "%s.jump", own_saves);
        mkdir(jump_saves, 0700);
        struct dirent** all;
        int n = scandir(jump_saves, &all, a_save, NULL); // (what an earlier one left)
        good = n >= 0;
        for (int i = 0; i < n; i++) snprintf(to, sizeof to, "%s/%s", jump_saves, all[i]->d_name), good &= unlink(to) == 0, free(all[i]);
        if (n >= 0) free(all);
        n = scandir(own_saves, &all, a_save, NULL), good &= n >= 0;
        for (int i = 0; i < n; i++) snprintf(from, sizeof from, "%s/%s", own_saves, all[i]->d_name), snprintf(to, sizeof to, "%s/%s", jump_saves, all[i]->d_name), good = good && copy_file(from, to), free(all[i]);
        if (n >= 0) free(all);
        if (good) saves = jump_saves;
    }
    pthread_mutex_unlock(&lock);
    return good;
}
static bool file_write(void* me, const char* name, const void* data, int32_t size) { // whole or not at all
    (void)me;
    char to[4096], part[4096];
    if (size < 0 || !place(to, name, "") || !place(part, name, ".part~")) return false;
    const int f = open(part, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (f < 0) return false;
    int32_t done = 0;
    while (done < size) {
        const ssize_t n = write(f, (const char*)data + done, (size_t)(size - done));
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        done += (int32_t)n;
    }
    const bool good = done == size && fsync(f) == 0;
    if (close(f) == 0 && good && rename(part, to) == 0) return true;
    unlink(part);
    return false;
}
static int32_t file_read(void* me, const char* name, void* data, int32_t room) {
    (void)me;
    char path[4096];
    FILE* f = place(path, name, "") ? fopen(path, "rb") : NULL;
    if (!f || room < 0) return f ? fclose(f), 0 : 0;
    const int32_t n = (int32_t)fread(data, 1, (size_t)room, f);
    fclose(f);
    return n;
}
static bool file_stat(const char* name, struct stat* s) { char path[4096]; return place(path, name, "") && stat(path, s) == 0 && S_ISREG(s->st_mode); }
static bool file_exists(void* me, const char* name) { (void)me; struct stat s; return file_stat(name, &s); }
static int32_t file_size(void* me, const char* name) { (void)me; struct stat s; return file_stat(name, &s) ? (int32_t)s.st_size : 0; }
static int64_t file_time(void* me, const char* name) { (void)me; struct stat s; return file_stat(name, &s) ? (int64_t)s.st_mtime : 0; }
static bool file_delete(void* me, const char* name) { (void)me; char path[4096]; return place(path, name, "") && unlink(path) == 0; }
static int by_name(const struct dirent** a, const struct dirent** b) { return strcmp((*a)->d_name, (*b)->d_name); }
static int a_save(const struct dirent* e) { const size_t n = strlen(e->d_name); return e->d_name[0] != '.' && !(n > 6 && !strcmp(e->d_name + n - 6, ".part~")); }
static int32_t file_list(int which, char name[300]) { // how many; the which-th's name
    char path[4096];
    struct dirent** all;
    if (!place(path, "x", "")) return 0;
    const int n = scandir(saves, &all, a_save, by_name);
    for (int i = 0; i < n; i++) {
        if (i == which) {
            char* to = name;
            for (const char* p = all[i]->d_name; *p; p++) {
                unsigned c;
                if (*p == '%' && sscanf(p + 1, "%2X", &c) == 1) *to++ = (char)c, p += 2;
                else *to++ = *p;
            }
            *to = 0;
        }
        free(all[i]);
    }
    if (n >= 0) free(all);
    return n < 0 ? 0 : n;
}
static int32_t file_count(void* me) { (void)me; return file_list(-1, NULL); }
static const char* file_name(void* me, int which, int32_t* size) {
    static __thread char name[300];
    name[0] = 0;
    file_list(which, name);
    if (size) *size = name[0] ? file_size(me, name) : 0;
    return name;
}
static bool quota(void* me, int32_t* all, int32_t* left) { (void)me; if (all) *all = 100 << 20; if (left) *left = 100 << 20; return true; }

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Woverride-init"
#pragma GCC diagnostic ignored "-Wpragmas"
#pragma GCC diagnostic ignored "-Winitializer-overrides"
static void* const plain[SLOTS] = {NONE};
static void* const apps[SLOTS] = {NONE, [0] = (void*)yes, [4] = (void*)spoken, [5] = (void*)spoken, [6] = (void*)has_app, [7] = (void*)has_dlc};
static void* const user[SLOTS] = {NONE, [0] = (void*)one, [2] = (void*)player};
static void* const utils[SLOTS] = {NONE, [2] = (void*)one, [4] = (void*)country, [9] = (void*)app_id};
static void* const storage[SLOTS] = {NONE, [0] = (void*)file_write, [1] = (void*)file_read, [2] = (void*)file_exists, [3] = (void*)file_delete, [10] = (void*)file_exists,
    [11] = (void*)file_exists, [12] = (void*)file_size, [13] = (void*)file_time, [15] = (void*)file_count, [16] = (void*)file_name, [17] = (void*)quota,
    [18] = (void*)yes, [19] = (void*)yes};
static void* const friends[SLOTS] = {NONE, [0] = (void*)called, [7] = (void*)empty};
#pragma GCC diagnostic pop

#define GIVES(function, table) OUT void* function(void) { static const Interface it = {table, #function}; look(); return owned ? (void*)&it : NULL; }
GIVES(SteamApps, apps) GIVES(SteamUser, user) GIVES(SteamUtils, utils) GIVES(SteamFriends, friends)
GIVES(SteamClient, plain) GIVES(SteamUserStats, plain) GIVES(SteamRemoteStorage, storage) GIVES(SteamNetworking, plain)
GIVES(SteamMatchmaking, plain) GIVES(SteamMatchmakingServers, plain) GIVES(SteamScreenshots, plain) GIVES(SteamController, plain)
GIVES(SteamUGC, plain) GIVES(SteamAppList, plain) GIVES(SteamMusic, plain) GIVES(SteamHTMLSurface, plain)
GIVES(SteamInventory, plain) GIVES(SteamVideo, plain)

OUT bool SteamAPI_Init(void) { look(); return owned; }
OUT bool SteamAPI_IsSteamRunning(void) { look(); return owned; }
OUT bool SteamAPI_RestartAppIfNecessary(uint32_t app) { (void)app; return false; }
OUT void SteamAPI_Shutdown(void) {}
OUT void SteamAPI_RunCallbacks(void) {}
OUT void SteamAPI_RegisterCallback(void* callback, int kind) { (void)callback; (void)kind; }
OUT void SteamAPI_UnregisterCallback(void* callback) { (void)callback; }
OUT void SteamAPI_RegisterCallResult(void* callback, uint64_t call) { (void)callback; (void)call; }
OUT void SteamAPI_UnregisterCallResult(void* callback, uint64_t call) { (void)callback; (void)call; }
OUT void SteamAPI_WriteMiniDump(uint32_t code, void* info, uint32_t build) { (void)code; (void)info; (void)build; }
OUT void SteamAPI_SetMiniDumpComment(const char* text) { (void)text; }
