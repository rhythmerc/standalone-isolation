// libsteam_api.so for where there is no Steam (the headset). It answers what the game asks from the record made by
// `iso_steam owned` (signed in to the player's own account) or by owned.c (with Steam running). Without a record it says that Steam is not there, and the game leaves by itself.
// It is offline: no friends, cloud, leaderboards or achievements. Only the calls the game looks up are here.
// The record: ISO_OWNED, else owned.txt beside this library. ISO_STEAM_LOG=1 prints each call that has no answer here.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
    if (!f) { fprintf(stderr, "steam stand-in: no record of ownership (%s): make one with iso_steam owned\n", path); return; }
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

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Woverride-init"
#pragma GCC diagnostic ignored "-Wpragmas"
#pragma GCC diagnostic ignored "-Winitializer-overrides"
static void* const plain[SLOTS] = {NONE};
static void* const apps[SLOTS] = {NONE, [0] = (void*)yes, [4] = (void*)spoken, [5] = (void*)spoken, [6] = (void*)has_app, [7] = (void*)has_dlc};
static void* const user[SLOTS] = {NONE, [0] = (void*)one, [2] = (void*)player};
static void* const utils[SLOTS] = {NONE, [2] = (void*)one, [4] = (void*)country, [9] = (void*)app_id};
static void* const friends[SLOTS] = {NONE, [0] = (void*)called, [7] = (void*)empty};
#pragma GCC diagnostic pop

#define GIVES(function, table) OUT void* function(void) { static const Interface it = {table, #function}; look(); return owned ? (void*)&it : NULL; }
GIVES(SteamApps, apps) GIVES(SteamUser, user) GIVES(SteamUtils, utils) GIVES(SteamFriends, friends)
GIVES(SteamClient, plain) GIVES(SteamUserStats, plain) GIVES(SteamRemoteStorage, plain) GIVES(SteamNetworking, plain)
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
