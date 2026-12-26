// The headset's side of the game (own_view.c, terminal.c, scene.c and the rest) in the PC's lifted game, for work without a headset: with ISO_LIVE=<path>
// the game tells its scene through a socket there, and hears from it, as the viewer's process does on the headset (pc_live.c is that end of it).
// Its own picture then needs no graphics card: what is left out of it is what costs.
#define _GNU_SOURCE
#include "pc_own.h"
#include "jump.h"
#include "own_view.h"
#include "carried.h"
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
// The controller, as quest_sdl.c has it: one, there from the start, that the viewer speaks for.
static int16_t pad_axes[6];
static uint32_t pad_buttons;
#define OUT __attribute__((visibility("default")))
typedef struct { uint64_t a, b; } Guid;
OUT int SDL_NumJoysticks(void) { return viewer >= 0; }
OUT int SDL_IsGameController(int i) { return i == 0 && viewer >= 0; }
static int opened;
OUT void* SDL_JoystickOpen(int i) { opened = 1; return i == 0 && viewer >= 0 ? pad_axes : NULL; }
OUT void* SDL_GameControllerOpen(int i) { return SDL_JoystickOpen(i); }
OUT void SDL_JoystickClose(void* j) { (void)j; }
OUT void SDL_GameControllerClose(void* c) { (void)c; }
OUT void* SDL_GameControllerGetJoystick(void* c) { return c; }
OUT int SDL_GameControllerGetAttached(void* c) { return c != NULL; }
OUT int SDL_JoystickInstanceID(void* j) { return j ? 0 : -1; }
OUT const char* SDL_GameControllerName(void* c) { return c ? "Xbox 360 Controller" : NULL; }
OUT void* SDL_HapticOpenFromJoystick(void* j) { (void)j; return NULL; }
OUT int16_t SDL_GameControllerGetAxis(void* c, int axis) { return c && axis >= 2 && axis < 6 ? __atomic_load_n(&pad_axes[axis], __ATOMIC_RELAXED) : 0; } // (she walks by the headset's steps)
OUT uint8_t SDL_GameControllerGetButton(void* c, int button) { return c && button >= 0 && button < 15 ? __atomic_load_n(&pad_buttons, __ATOMIC_RELAXED) >> button & 1 : 0; }
OUT Guid SDL_JoystickGetGUID(void* j) { return j ? (Guid){0x0000028e0000045eull, 1} : (Guid){0, 0}; }
OUT void SDL_JoystickGetGUIDString(Guid g, char* to, int size) { snprintf(to, (size_t)size, "%016lx%016lx", (unsigned long)g.a, (unsigned long)g.b); }

static void* listens(void* none) {
    PcSays says;
    while (all_of(viewer, &says, sizeof says)) {
        if (says.kind == PC_HEAD) game_head(&says.is.head);
        if (says.kind == PC_PAD) { for (int i = 0; i < 6; i++) __atomic_store_n(&pad_axes[i], says.is.pad.axes[i], __ATOMIC_RELAXED); __atomic_store_n(&pad_buttons, says.is.pad.buttons, __ATOMIC_RELAXED); }
        if (says.kind == PC_JUMP) game_jump(says.is.names[0], says.is.names[1]);
        if (says.kind == PC_SOUND) game_sound(strdup(says.is.names[0])); // (a name that lasts)
    }
    SAY("the viewer has gone\n");
    _exit(0);
    return none;
}
static int told_of; // (frames left of draws_nothing's tale)
static void pad_comes(void) { // (as the game does when it hears that one has come: 0xB7CEB0, with its number; an event of our own does not get there)
    static int frames;
    if (!opened && frames++ > 60) guest_call(0xB7CEB0, 0, 0, 0);
}
static void frame_begins(void) { if (told_of > 0) told_of--, printf("draw: ---- a frame\n"); pad_comes(), own_wait(), jump_frame(), sounds_frame(), pc_probe(); }
static void frame_ends(void) {
    LiveFrame f;
    LiveLists l;
    if (viewer < 0 || !scene_read(&f, &l)) return;
    pc_probe_scene(&f, &l);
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
// (The probe can have them told of, though: draws:N, for N frames, what each draws into, where on it, and the pictures it has.)
void pc_draws(int frames) { told_of = frames; }
static int draws_told(void) { // (and whether it is to be done: draws:N is, for what is drawn into pictures of the interface's own)
    if (told_of <= 0) return 0;
    void (*const get)(unsigned, int*) = (void (*)(unsigned, int*))dlsym(RTLD_DEFAULT, "glGetIntegerv");
    static void (*of)(unsigned, unsigned, unsigned, int*), (*level)(unsigned, int, unsigned, int*), (*at)(unsigned, unsigned, int*);
    if (!of) {
        void* (*const real)(const char*) = (void* (*)(const char*))dlsym(RTLD_NEXT, "SDL_GL_GetProcAddress");
        *(void**)&of = real("glGetFramebufferAttachmentParameteriv"), *(void**)&level = real("glGetTextureLevelParameteriv"), *(void**)&at = real("glGetIntegeri_v");
    }
    if (!get || !of || !level || !at) return 0;
    int view[4] = {0}, target = 0, kind = 0, name = 0, w = 0, h = 0, program = 0;
    get(0x0BA2, view), get(0x8CA6, &target), get(0x8B8D, &program);
    if (target) of(0x8CA9, 0x8CE0, 0x8CD0, &kind), of(0x8CA9, 0x8CE0, 0x8CD1, &name);
    if (kind == 0x1702 && name) level((unsigned)name, 0, 0x1000, &w), level((unsigned)name, 0, 0x1001, &h);
    char pictures[160] = "";
    for (unsigned i = 0; i < 4; i++) {
        int is = 0, pw = 0, ph = 0;
        at(0x8069, i, &is);
        if (is) level((unsigned)is, 0, 0x1000, &pw), level((unsigned)is, 0, 0x1001, &ph), snprintf(pictures + strlen(pictures), sizeof pictures - strlen(pictures), " %d:%dx%d", is, pw, ph);
    }
    printf("draw: into %d:%dx%d view %d %d %d %d program %d of%s\n", name, w, h, view[0], view[1], view[2], view[3], program, pictures);
    static int kept;
    if (w > 1200 && h > 500 && !(w == 1280 && h == 720)) { // the radial menu's: it goes to a file, as it is before this draw
        static unsigned char all[1400 * 700 * 4];
        void (*const image)(unsigned, int, unsigned, unsigned, int, void*) = (void (*)(unsigned, int, unsigned, unsigned, int, void*))dlsym(RTLD_DEFAULT, "glGetTextureImage");
        const char* const path = getenv("ISO_PROBE");
        char to[512];
        if (image && path && w <= 1400 && h <= 700 && kept++ < 400) {
            int pack = 0;
            void (*const bind)(unsigned, unsigned) = (void (*)(unsigned, unsigned))dlsym(RTLD_DEFAULT, "glBindBuffer");
            unsigned (*const wrong)(void) = (unsigned (*)(void))dlsym(RTLD_DEFAULT, "glGetError");
            get(0x88ED, &pack), bind(0x88EB, 0), wrong();
            image((unsigned)name, 0, 0x1908, 0x1401, sizeof all, all);
            const unsigned is = wrong();
            bind(0x88EB, (unsigned)pack);
            if (pack || is) printf("draw: a buffer %d was there, %x\n", pack, is);
            snprintf(to, sizeof to, "%s.%dx%d.rgba", path, w, h);
            FILE* const f = fopen(to, "wb");
            if (f) fwrite(all, 4, (size_t)(w * h), f), fclose(f);
        }
    }
    return w && !(w == 1280 && h == 720);
}
typedef void (*Draws)(long, long, long, long, long, long, long, long);
static Draws reals[16];
#define SLOT(n) static void draws_##n(long a, long b, long c, long d, long e, long f, long g, long h) { if (draws_told()) reals[n](a, b, c, d, e, f, g, h); }
SLOT(0) SLOT(1) SLOT(2) SLOT(3) SLOT(4) SLOT(5) SLOT(6) SLOT(7) SLOT(8) SLOT(9) SLOT(10) SLOT(11) SLOT(12) SLOT(13) SLOT(14) SLOT(15)
static void draws_nothing(void) {}
static void* drawn(const char* name, void* real) { // (one for each, as each has its own real one)
    static const Draws slots[16] = {draws_0, draws_1, draws_2, draws_3, draws_4, draws_5, draws_6, draws_7, draws_8, draws_9, draws_10, draws_11, draws_12, draws_13, draws_14, draws_15};
    static const char* names[16];
    static int n;
    if (strncmp(name, "glDraw", 6)) return (void*)draws_nothing;
    for (int i = 0; i < n; i++) if (!strcmp(names[i], name)) return (void*)slots[i];
    if (n == 16) return (void*)draws_nothing;
    names[n] = strdup(name), reals[n] = (Draws)real;
    return (void*)slots[n++];
}
__attribute__((visibility("default"))) void* SDL_GL_GetProcAddress(const char* name) {
    static void* (*real)(const char*);
    if (!real) real = (void* (*)(const char*))dlsym(RTLD_NEXT, "SDL_GL_GetProcAddress");
    const int draws = !strncmp(name, "glDraw", 6) && strncmp(name, "glDrawBuffer", 12);
    return viewer >= 0 && (draws || !strncmp(name, "glMultiDraw", 11) || !strncmp(name, "glDispatchCompute", 17) || !strncmp(name, "glBlitFramebuffer", 17)) && !getenv("ISO_DRAWS") ? drawn(name, real(name)) : real(name);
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
    terminal_begin(guest_call_with), carried_begin(guest_call_with, guest_floats), jump_begin(guest_call_with, saves_aside), sounds_begin(guest_call_with);
    pthread_t t;
    pthread_create(&t, NULL, listens, NULL);
    SAY("the viewer is there\n");
}
