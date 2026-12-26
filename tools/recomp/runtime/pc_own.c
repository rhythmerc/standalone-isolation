// The headset's side of the game (own_view.c, terminal.c, scene.c and the rest) in the PC's lifted game, for work without a headset: with ISO_LIVE=<path>
// the game tells its scene through a socket there, and hears from it, as the viewer's process does on the headset (pc_live.c is that end of it).
// Its own picture then needs no graphics card: what is left out of it is what costs.
#define _GNU_SOURCE
#include "pc_own.h"
#include "jump.h"
#include "own_view.h"
#include "scene.h"
#include "sounds.h"
#include "steps.h"
#include "terminal.h"
#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#define SAY(...) dprintf(2, "own: " __VA_ARGS__)
static int viewer = -1;
static int whole(int to, const void* data, size_t size) {
    for (const char* p = data; size;) { const ssize_t n = send(to, p, size, MSG_NOSIGNAL); if (n <= 0) return 0; p += n, size -= (size_t)n; }
    return 1;
}
static int all_of(int from, void* data, size_t size) {
    for (char* p = data; size;) { const ssize_t n = recv(from, p, size, 0); if (n <= 0) return 0; p += n, size -= (size_t)n; }
    return 1;
}
static void* listens(void* none) {
    PcSays says;
    while (all_of(viewer, &says, sizeof says)) {
        if (says.kind == PC_HEAD) game_head(&says.is.head);
        if (says.kind == PC_JUMP) game_jump(says.is.names[0], says.is.names[1]);
        if (says.kind == PC_SOUND) game_sound(strdup(says.is.names[0])); // (a name that lasts)
    }
    SAY("the viewer has gone\n");
    _exit(0);
    return none;
}
static void frame_begins(void) { own_wait(), jump_frame(), sounds_frame(); }
static void frame_ends(void) {
    LiveFrame f;
    LiveLists l;
    if (viewer < 0 || !scene_read(&f, &l)) return;
    (void)(whole(viewer, &f, sizeof f) && whole(viewer, l.changed, f.changed * sizeof *l.changed) && whole(viewer, l.removed, f.removed * sizeof *l.removed) && whole(viewer, l.bones, f.bones * 48ul)
        && whole(viewer, l.parts, f.parts * sizeof *l.parts) && whole(viewer, l.clouds, f.clouds * sizeof *l.clouds) && whole(viewer, l.puffs, f.puffs * sizeof *l.puffs));
}
static int saves_aside(void) {
    void* const library = dlopen("libsteam_api.so", RTLD_NOW);
    int (*const aside)(void) = library ? (int (*)(void))dlsym(library, "standin_saves_aside") : NULL;
    return aside && aside();
}
// A level's script, as the game reads it (as quest_run.c's my_fread).
static FILE* scripts[4], *logo;
#define OPENS(name) __attribute__((visibility("default"))) FILE* name(const char* path, const char* how) { \
    static FILE* (*real)(const char*, const char*); \
    if (!real) real = (FILE* (*)(const char*, const char*))dlsym(RTLD_NEXT, #name); \
    FILE* const f = real(path, how); \
    const char* const last = strrchr(path, '/'); \
    if (f && viewer >= 0 && last && !strcasecmp(last + 1, "commands.bin")) for (int i = 0; i < 4; i++) if (!scripts[i]) { scripts[i] = f; break; } \
    if (f && viewer >= 0 && last && (!strcasecmp(last + 1, "loading_ident.webm") || !strcasecmp(last + 1, "fox_ident.webm") || !strcasecmp(last + 1, "ca_feral_ident.webm"))) logo = f; \
    return f; \
}
OPENS(fopen) OPENS(fopen64)
__attribute__((visibility("default"))) int fclose(FILE* f) {
    static int (*real)(FILE*);
    if (!real) real = (int (*)(FILE*))dlsym(RTLD_NEXT, "fclose");
    if (f == logo) logo = NULL;
    for (int i = 0; i < 4; i++) if (scripts[i] == f) scripts[i] = NULL;
    return real(f);
}
__attribute__((visibility("default"))) size_t fread(void* to, size_t one, size_t many, FILE* f) {
    static size_t (*real)(void*, size_t, size_t, FILE*);
    if (!real) real = (size_t (*)(void*, size_t, size_t, FILE*))dlsym(RTLD_NEXT, "fread");
    const size_t n = real(to, one, many, f);
    if (n * one > 100000) for (int i = 0; i < 4; i++) if (scripts[i] == f) { SAY("the level's script: %d links changed\n", terminal_script(to, n * one)); break; }
    return n;
}
// The companies' films are over at once (as quest_run.c's film_step, that waits for a button).
static void film_step(void) {
    if (!logo) return;
    const uint64_t flash = *(const uint64_t*)(guest_first() + 0x38), held = flash ? *(const uint64_t*)(flash + 8) : 0;
    const uint64_t at = held ? *(const uint64_t*)(held + 0x7c0) : 0, film = at ? *(const uint64_t*)at : 0, player = film ? *(const uint64_t*)(film + 0x630) : 0;
    const uint64_t reader = player ? *(const uint64_t*)(player + 0x88) : 0;
    if (reader && *(FILE* const*)(reader + 8) == logo) *(uint32_t*)(film + 8) = *(const uint32_t*)(film + 0xc), logo = NULL;
}
// Nothing of its picture is seen: what draws does nothing, so that a screen of software has no shaders to compile (minutes, for a level).
static void draws_nothing(void) {}
__attribute__((visibility("default"))) void* SDL_GL_GetProcAddress(const char* name) {
    static void* (*real)(const char*);
    if (!real) real = (void* (*)(const char*))dlsym(RTLD_NEXT, "SDL_GL_GetProcAddress");
    const int draws = !strncmp(name, "glDraw", 6) && strncmp(name, "glDrawBuffer", 12);
    return viewer >= 0 && (draws || !strncmp(name, "glMultiDraw", 11) || !strncmp(name, "glDispatchCompute", 17) || !strncmp(name, "glBlitFramebuffer", 17)) && !getenv("ISO_DRAWS") ? (void*)draws_nothing : real(name);
}
void pc_own_begin(void) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    const char* const path = getenv("ISO_LIVE");
    if (!path) return;
    struct sockaddr_un at = {.sun_family = AF_UNIX};
    snprintf(at.sun_path, sizeof at.sun_path, "%s", path);
    const int s = socket(AF_UNIX, SOCK_STREAM, 0);
    if (s < 0 || connect(s, (struct sockaddr*)&at, sizeof at)) { SAY("no viewer at %s\n", path); return; }
    viewer = s;
    if (!steps_begin(guest_around, guest_instead, guest_call) || !guest_around(0xb99a30, frame_begins, NULL) || !guest_around(0xc28c30, own_view_step, NULL)
        || !guest_around(0xb99a60, own_view_look, NULL) || !guest_around(0xbf98f0, own_view_look, NULL) || !guest_around(0xc269f0, own_uses, own_uses_after)
        || !guest_around(0xd000c0, terminal_roll, terminal_rolled) || !guest_instead(0xcd5270, NULL) || !guest_instead(0xcd5660, NULL) || !guest_around(0xb99fa0, NULL, frame_ends) || !guest_around(0x1917e90, film_step, NULL)) { SAY("a step is missing\n"); abort(); } // (as quest_run.c)
    terminal_begin(guest_call_with), jump_begin(guest_call_with, saves_aside), sounds_begin(guest_call_with);
    pthread_t t;
    pthread_create(&t, NULL, listens, NULL);
    SAY("the viewer is there\n");
}
