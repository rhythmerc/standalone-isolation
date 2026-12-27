// libplayer.so: what the game finds in place of SDL 2, SDL_image, Fontconfig, curl and OpenGL on the headset. One window that is
// always there and in front, no network, and a graphics card that takes every call and draws nothing: for running and timing
// the game's own code before the renderer is joined to it. Callbacks are the game's addresses, called as they are (runtime/quest.c).
//
//   ISO_KEYS="<second>:<key>[*<seconds held>] ..."   keys pressed by themselves (Return, Escape, Up, Down, Left, Right, Space, letters);
//                 Stick, StickBack, StickLeft, StickRight, LookLeft, LookRight, LookUp and LookDown: a controller's sticks (ISO_PAD=1);
//                 "@<part of a path>" in it waits until the game has opened such a file, and the seconds count from then
//   ISO_FPS=36                                       frames no closer together than that
//   ISO_GL=1                                         names each GL question that has no answer here
#define _GNU_SOURCE
#include "menu_stick.h"
#include <aaudio/AAudio.h>
#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>
#include "quest_ears.h"
#include "quest_room.h"
#include "quest_ui.h"
#define SAY(...) dprintf(2, "player: " __VA_ARGS__)
enum { WIDTH = 1920, HEIGHT = 1080 }; // the window: only the interface is drawn in it (quest_ui.c), on a layer as large (viewer.cpp)

static double now(void) {
    static double from;
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    const double s = (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
    if (from == 0) from = s;
    return s - from;
}
static uint32_t ticks(void) { return (uint32_t)(now() * 1e3) + 1; }
static void wait_for(double s) { if (s > 0) { const struct timespec t = {(time_t)s, (long)((s - (double)(time_t)s) * 1e9)}; nanosleep(&t, NULL); } }

// ---- events ----
typedef union { uint32_t type; struct { uint32_t type, time, window; uint8_t event, pad[3]; int32_t a, b; } window; struct { uint32_t type, time, window; uint8_t down, again, pad[2]; int32_t code, key; uint16_t with; uint32_t unused; } key; uint8_t all[56]; } Event;
_Static_assert(sizeof(Event) == 56, "SDL_Event");
enum { QUEUE = 4096 };
static Event queue[QUEUE];
static unsigned put, got;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t some = PTHREAD_COND_INITIALIZER;
int SDL_PushEvent(const Event* e) {
    pthread_mutex_lock(&lock);
    const int room = put - got < QUEUE;
    if (room) { queue[put % QUEUE] = *e; if (!queue[put % QUEUE].window.time) queue[put % QUEUE].window.time = ticks(); put++; }
    pthread_cond_signal(&some);
    pthread_mutex_unlock(&lock);
    return room ? 1 : -1;
}
int SDL_WaitEventTimeout(Event* to, int ms) {
    struct timespec until;
    clock_gettime(CLOCK_REALTIME, &until);
    until.tv_sec += ms / 1000, until.tv_nsec += (long)(ms % 1000) * 1000000;
    if (until.tv_nsec >= 1000000000) until.tv_nsec -= 1000000000, until.tv_sec++;
    pthread_mutex_lock(&lock);
    while (put == got) if (ms < 0 ? pthread_cond_wait(&some, &lock) : pthread_cond_timedwait(&some, &lock, &until)) break;
    const int is = put != got;
    if (is) { if (to) *to = queue[got % QUEUE]; got++; }
    pthread_mutex_unlock(&lock);
    return is;
}
int SDL_WaitEvent(Event* to) { return SDL_WaitEventTimeout(to, -1); }
uint32_t SDL_RegisterEvents(int count) { static uint32_t next = 0x8000; return __atomic_fetch_add(&next, (uint32_t)count, __ATOMIC_SEQ_CST); }

// ---- keys ----
static uint32_t front;
static uint8_t keys[512];
static const struct { const char* name; int code, key; } named[] = {{"Return", 40, 13}, {"Escape", 41, 27}, {"Space", 44, ' '}, {"Right", 79, 79 | 1 << 30}, {"Left", 80, 80 | 1 << 30}, {"Down", 81, 81 | 1 << 30}, {"Up", 82, 82 | 1 << 30}};
const uint8_t* SDL_GetKeyboardState(int* count) { if (count) *count = 512; return keys; }
int SDL_GetKeyFromScancode(int code) {
    if (code >= 4 && code < 30) return 'a' + code - 4;
    if (code >= 30 && code < 39) return '1' + code - 30;
    static const struct { int code, key; } others[] = {{39, '0'}, {40, 13}, {41, 27}, {42, 8}, {43, 9}, {44, ' '}, {45, '-'}, {46, '='}, {47, '['}, {48, ']'}, {49, '\\'}, {51, ';'}, {52, '\''}, {53, '`'}, {54, ','}, {55, '.'}, {56, '/'}, {76, 127}};
    for (unsigned i = 0; i < sizeof others / sizeof *others; i++) if (others[i].code == code) return others[i].key;
    return code | 1 << 30;
}
const char* SDL_GetKeyName(int key) {
    static __thread char one[2];
    for (unsigned i = 0; i < sizeof named / sizeof *named; i++) if (named[i].key == key) return named[i].name;
    one[0] = key > 32 && key < 127 ? (char)(key >= 'a' && key <= 'z' ? key - 32 : key) : 0;
    return one;
}
static void press(int code, int key, int down) {
    keys[code] = (uint8_t)down;
    Event e = {.key = {.type = down ? 0x300 : 0x301, .window = front, .down = (uint8_t)down, .code = code, .key = key}};
    SDL_PushEvent(&e);
}
static double pad_said; // when the app last spoke to us: it does each frame it shows
static int16_t pad_axes[6];
static uint32_t pad_buttons;
static unsigned pad_presses; // how often one of A, B, X, Y, back or start went down
__attribute__((visibility("default"))) unsigned player_presses(void) { return __atomic_load_n(&pad_presses, __ATOMIC_RELAXED); }
__attribute__((visibility("default"))) void player_pad(const int16_t* axes, uint32_t buttons) {
    for (int i = 0; i < 6; i++) __atomic_store_n(&pad_axes[i], axes[i], __ATOMIC_RELAXED);
    if (buttons & ~__atomic_load_n(&pad_buttons, __ATOMIC_RELAXED) & 0x5F) __atomic_fetch_add(&pad_presses, 1, __ATOMIC_RELAXED);
    __atomic_store_n(&pad_buttons, buttons, __ATOMIC_RELAXED);
    pad_said = now();
}
static char opened[64][160];
static unsigned opened_count;
__attribute__((visibility("default"))) void player_opened(const char* path) { snprintf(opened[__atomic_fetch_add(&opened_count, 1, __ATOMIC_SEQ_CST) % 64], sizeof *opened, "%s", path); }
static double typing_from;
static void wait_opened(const char* part) {
    for (unsigned next = 0;; wait_for(.02))
        for (; next < __atomic_load_n(&opened_count, __ATOMIC_SEQ_CST); next++) if (strstr(opened[next % 64], part)) { typing_from = now(); SAY("%.1f s: it opened %s\n", now(), part); return; }
}
static void* typist(void* list) {
    char* rest = strdup(list);
    for (char* one; (one = strsep(&rest, " "));) {
        double at = 0, held = .12;
        char name[32];
        if (*one == '@') { wait_opened(one + 1); continue; }
        if (sscanf(one, "%lf:%31[^*]*%lf", &at, name, &held) < 2) continue;
        static const struct { const char* name; int axis, to; } sticks[] = {{"Stick", 1, -32767}, {"StickBack", 1, 32767}, {"StickLeft", 0, -32767}, {"StickRight", 0, 32767},
                                                                          {"LookLeft", 2, -32767}, {"LookRight", 2, 32767}, {"LookUp", 3, -32767}, {"LookDown", 3, 32767}};
        int stick = -1;
        for (int i = 0; i < 8; i++) if (!strcmp(name, sticks[i].name)) stick = i;
        if (stick >= 0) {
            wait_for(typing_from + at - now());
            SAY("%.1f s: %s\n", now(), name);
            int16_t* const axis = &pad_axes[sticks[stick].axis];
            __atomic_store_n(axis, sticks[stick].to, __ATOMIC_RELAXED), wait_for(held), __atomic_store_n(axis, 0, __ATOMIC_RELAXED);
            continue;
        }
        int code = 0, key = 0;
        if (!name[1]) code = name[0] - 'a' + 4, key = name[0];
        for (unsigned i = 0; i < sizeof named / sizeof *named; i++) if (!strcmp(named[i].name, name)) code = named[i].code, key = named[i].key;
        if (code <= 0 || code > 255) continue;
        wait_for(typing_from + at - now());
        SAY("%.1f s: %s\n", now(), name);
        press(code, key, 1), wait_for(held), press(code, key, 0);
    }
    return NULL;
}
uint32_t SDL_GetMouseState(int* x, int* y) { if (x) *x = WIDTH / 2; if (y) *y = HEIGHT / 2; return 0; }

// ---- the window ----
typedef struct { uint32_t format; int w, h, rate; void* own; } Mode;
typedef struct { uint32_t id; int w, h, least_w, least_h, most_w, most_h; char title[128]; uint32_t flags; } Window;
enum { WINDOWS = 64, SHOWN = 4, IN_FRONT = 0x200 | 0x400 };
static Window windows[WINDOWS];
static uint32_t window_count; // (`front`: the one with the keys, the first of more than a few pixels)
static const Mode the_mode = {0x16161804, WIDTH, HEIGHT, 60, NULL}; // RGB888
static void tell(const Window* w, int event, int a, int b) { Event e = {.window = {.type = 0x200, .window = w->id, .event = (uint8_t)event, .a = a, .b = b}}; SDL_PushEvent(&e); }
static void to_front(Window* w) {
    if (front || w->w < 64 || !(w->flags & SHOWN)) return;
    front = w->id, w->flags |= IN_FRONT;
    tell(w, 12, 0, 0), tell(w, 10, 0, 0); // in front, the mouse in it
    if (getenv("ISO_PAD")) { Event e = {.window = {.type = 0x653}}; SDL_PushEvent(&e); } // (a controller has come: number 0)
    pthread_t t;
    if (getenv("ISO_KEYS")) pthread_create(&t, NULL, typist, getenv("ISO_KEYS"));
}
void* SDL_CreateWindow(const char* title, int x, int y, int w, int h, uint32_t flags) {
    (void)x, (void)y;
    if (window_count == WINDOWS) return NULL;
    Window* const v = &windows[window_count++];
    *v = (Window){.id = window_count, .w = w, .h = h, .flags = flags & ~(8u | IN_FRONT)};
    if (!(flags & 8)) v->flags |= SHOWN;
    snprintf(v->title, sizeof v->title, "%s", title ? title : "");
    SAY("%.1f s: window %u, %d x %d%s\n", now(), v->id, w, h, flags & 8 ? ", hidden" : "");
    if (v->flags & SHOWN) tell(v, 1, 0, 0), tell(v, 3, 0, 0); // shown, to be drawn
    to_front(v);
    return v;
}
void SDL_DestroyWindow(Window* v) { if (front == v->id) front = 0; v->flags = 0; }
void SDL_ShowWindow(Window* v) { if (v->flags & SHOWN) return; v->flags |= SHOWN; tell(v, 1, 0, 0), tell(v, 3, 0, 0), to_front(v); }
void SDL_HideWindow(Window* v) { if (!(v->flags & SHOWN)) return; v->flags &= ~(uint32_t)(SHOWN | IN_FRONT); if (front == v->id) front = 0; tell(v, 2, 0, 0); }
void SDL_RaiseWindow(Window* v) { to_front(v); }
uint32_t SDL_GetWindowFlags(Window* v) { return v->flags; }
void* SDL_GetWindowFromID(uint32_t id) { return id && id <= window_count ? &windows[id - 1] : NULL; }
void SDL_GetWindowSize(Window* v, int* w, int* h) { if (w) *w = v->w; if (h) *h = v->h; }
void SDL_SetWindowSize(Window* v, int w, int h) { if (w == v->w && h == v->h) return; v->w = w, v->h = h; tell(v, 5, w, h), tell(v, 6, w, h), to_front(v); }
void SDL_GetWindowPosition(Window* v, int* x, int* y) { (void)v; if (x) *x = 0; if (y) *y = 0; }
void SDL_GetWindowMinimumSize(Window* v, int* w, int* h) { if (w) *w = v->least_w; if (h) *h = v->least_h; }
void SDL_GetWindowMaximumSize(Window* v, int* w, int* h) { if (w) *w = v->most_w; if (h) *h = v->most_h; }
void SDL_SetWindowMinimumSize(Window* v, int w, int h) { v->least_w = w, v->least_h = h; }
void SDL_SetWindowMaximumSize(Window* v, int w, int h) { v->most_w = w, v->most_h = h; }
const char* SDL_GetWindowTitle(Window* v) { return v->title; }
void SDL_SetWindowTitle(Window* v, const char* title) { snprintf(v->title, sizeof v->title, "%s", title); }
int SDL_SetWindowFullscreen(Window* v, uint32_t how) { v->flags = (v->flags & ~0x1001u) | (how & 0x1001); return 0; }
int SDL_GetWindowDisplayIndex(void* v) { (void)v; return 0; }
int SDL_GetWindowWMInfo(void* v, void* to) { (void)v, (void)to; return 0; }
int SDL_GetNumVideoDisplays(void) { return 1; }
int SDL_GetNumDisplayModes(int d) { (void)d; return 1; }
int SDL_GetDisplayMode(int d, int n, Mode* to) { (void)d, (void)n; *to = the_mode; return 0; }
int SDL_GetCurrentDisplayMode(int d, Mode* to) { (void)d; *to = the_mode; return 0; }
int SDL_GetDesktopDisplayMode(int d, Mode* to) { (void)d; *to = the_mode; return 0; }
int SDL_GetDisplayBounds(int d, int* to) { (void)d; to[0] = to[1] = 0, to[2] = WIDTH, to[3] = HEIGHT; return 0; }
const char* SDL_GetDisplayName(int d) { (void)d; return "Headset"; }
int SDL_ShowMessageBox(const struct { uint32_t flags; void* window; const char *title, *text; }* box, int* button) { SAY("message: %s: %s\n", box->title, box->text); if (button) *button = 0; return 0; }

// ---- pictures: the pointer's and the window's, which nobody sees ----
typedef struct { void* palette; uint32_t format; uint8_t bits, bytes, pad[2]; uint32_t r, g, b, a; } Format;
typedef struct { uint32_t flags; Format* format; int w, h, pitch; void *pixels, *user; int locked; void* lock; int clip[4]; void* map; int uses; } Surface;
Surface* SDL_CreateRGBSurface(uint32_t flags, int w, int h, int depth, uint32_t r, uint32_t g, uint32_t b, uint32_t a) {
    (void)flags;
    static Format formats[64]; static unsigned next;
    Format* const f = &formats[next++ % 64];
    *f = (Format){NULL, 0x16362004, (uint8_t)depth, (uint8_t)(depth / 8), {0}, r, g, b, a};
    Surface* const s = calloc(1, sizeof *s);
    *s = (Surface){.format = f, .w = w, .h = h, .pitch = (w * depth / 8 + 3) & ~3, .clip = {0, 0, w, h}, .uses = 1};
    s->pixels = calloc((size_t)h + 1, (size_t)s->pitch);
    return s;
}
Surface* SDL_CreateRGBSurfaceFrom(void* pixels, int w, int h, int depth, int pitch, uint32_t r, uint32_t g, uint32_t b, uint32_t a) {
    Surface* const s = SDL_CreateRGBSurface(0, w, h, depth, r, g, b, a);
    if (pixels && pitch == s->pitch) memcpy(s->pixels, pixels, (size_t)h * (size_t)pitch);
    return s;
}
Surface* SDL_ConvertSurface(Surface* s, const Format* f, uint32_t flags) { return SDL_CreateRGBSurface(flags, s->w, s->h, f->bits, f->r, f->g, f->b, f->a); }
void SDL_FreeSurface(Surface* s) { if (s) free(s->pixels), free(s); }
int SDL_LockSurface(Surface* s) { (void)s; return 0; }
void SDL_UnlockSurface(Surface* s) { (void)s; }
int SDL_PixelFormatEnumToMasks(uint32_t format, int* bits, uint32_t* r, uint32_t* g, uint32_t* b, uint32_t* a) { (void)format; *bits = 32, *r = 0xff0000, *g = 0xff00, *b = 0xff, *a = 0xff000000; return 1; }
Surface* IMG_Load_RW(void* from, int close) { (void)from, (void)close; return SDL_CreateRGBSurface(0, 32, 32, 32, 0xff0000, 0xff00, 0xff, 0xff000000); }
Surface* IMG_LoadTGA_RW(void* from) { return IMG_Load_RW(from, 0); }
static char a_cursor;
void* SDL_CreateSystemCursor(int which) { (void)which; return &a_cursor; }
void* SDL_CreateColorCursor(Surface* s, int x, int y) { (void)s, (void)x, (void)y; return &a_cursor; }
// Files, as SDL's: a table of functions the game may call itself.
typedef struct Rw { int64_t (*size)(struct Rw*); int64_t (*seek)(struct Rw*, int64_t, int); size_t (*read)(struct Rw*, void*, size_t, size_t); size_t (*write)(struct Rw*, const void*, size_t, size_t); int (*close)(struct Rw*); uint32_t type; FILE* f; } Rw;
static int64_t rw_seek(Rw* r, int64_t to, int how) { fseeko(r->f, to, how); return ftello(r->f); }
static int64_t rw_size(Rw* r) { const int64_t at = ftello(r->f); fseeko(r->f, 0, SEEK_END); const int64_t n = ftello(r->f); fseeko(r->f, at, SEEK_SET); return n; }
static size_t rw_read(Rw* r, void* to, size_t size, size_t n) { return fread(to, size, n, r->f); }
static size_t rw_write(Rw* r, const void* from, size_t size, size_t n) { return fwrite(from, size, n, r->f); }
static int rw_close(Rw* r) { fclose(r->f); free(r); return 0; }
static Rw* rw(FILE* f) { if (!f) return NULL; Rw* const r = malloc(sizeof *r); *r = (Rw){rw_size, rw_seek, rw_read, rw_write, rw_close, 0, f}; return r; }
Rw* SDL_RWFromFile(const char* path, const char* how) { return rw(fopen(path, how)); }
Rw* SDL_RWFromMem(void* at, int size) { return rw(fmemopen(at, (size_t)size, "r+")); }

// ---- time ----
typedef struct { uint32_t every, (*to)(uint32_t, void*); void* with; int id; } Timer;
static int timers_gone[1024];
static void* timer(void* given) {
    Timer t = *(Timer*)given;
    free(given);
    for (double at = now() + t.every * 1e-3;; at += t.every * 1e-3) {
        wait_for(at - now());
        if (__atomic_load_n(&timers_gone[t.id % 1024], __ATOMIC_ACQUIRE) == t.id || !(t.every = t.to(t.every, t.with))) return NULL;
    }
}
int SDL_AddTimer(uint32_t every, uint32_t (*to)(uint32_t, void*), void* with) {
    static int next;
    Timer* const t = malloc(sizeof *t);
    *t = (Timer){every ? every : 1, to, with, __atomic_add_fetch(&next, 1, __ATOMIC_SEQ_CST)};
    const int id = t->id;
    pthread_t thread;
    pthread_attr_t a;
    pthread_attr_init(&a), pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    pthread_create(&thread, &a, timer, t);
    return id;
}
int SDL_RemoveTimer(int id) { __atomic_store_n(&timers_gone[id % 1024], id, __ATOMIC_RELEASE); return 1; }
void SDL_Delay(uint32_t ms) { wait_for(ms * 1e-3); }

// ---- sound: the game mixes on a thread of ours, as fast as the headset plays ----
// It mixes for eight speakers around her, and quest_ears.c makes two ears' worth of them, or what two speakers would have (the panel's "Sound").
__attribute__((visibility("default"))) int player_speakers(void) { return EARS_IN; }
// How it is heard, as the viewer's options say (viewer/debug_panel.h, Sound), at any time: spatial or not; how large her ears are and how much the walls
// give back, in percent; and how many sounds at a time are had each from where it is (0: none, all as the game's mixer has it, and no walls).
static int spatial = 1, ears_of = 100, walls_give = 100, singly = ROOM_MOST;
#define IS(what) __atomic_load_n(&what, __ATOMIC_RELAXED)
__attribute__((visibility("default"))) void player_sound(int around, int ears, int walls, int sounds) {
    __atomic_store_n(&spatial, around, __ATOMIC_RELAXED), __atomic_store_n(&ears_of, ears < 75 ? 75 : ears > 135 ? 135 : ears, __ATOMIC_RELAXED);
    __atomic_store_n(&walls_give, walls < 0 ? 0 : walls > 400 ? 400 : walls, __ATOMIC_RELAXED), __atomic_store_n(&singly, sounds < 0 ? 0 : sounds > ROOM_MOST ? ROOM_MOST : sounds, __ATOMIC_RELAXED);
}
__attribute__((visibility("default"))) int player_wants_walls(void) { return IS(spatial) && IS(walls_give) && IS(singly); }
// What is heard now was mixed a while ago, for where she looked then: it waits in the mixer's own pieces, of 1024 frames. So it is known when she
// looked where, and all of it is turned back by how far she has turned since, and looked up or down.
enum { LOOKS = 64 };
static struct { double at, right, up; } looks[LOOKS], newest;
static unsigned looked;
static pthread_mutex_t looks_lock = PTHREAD_MUTEX_INITIALIZER;
__attribute__((visibility("default"))) void player_looks(double right, double up, int mixed) {
    pthread_mutex_lock(&looks_lock);
    if (!mixed) newest.right = right, newest.up = up;
    else looks[looked % LOOKS].at = now(), looks[looked % LOOKS].right = right, looks[looked++ % LOOKS].up = up;
    pthread_mutex_unlock(&looks_lock);
}
enum { MIXER = 0x47904f0, WAITING = 0xe0, AHEAD = 1024 }; // CAkSinkXAudio2, the one there is; how many of its pieces are handed over and not played
static double waits(void) {
    const uint64_t mixer = *(const volatile uint64_t*)(uintptr_t)MIXER;
    const int pieces = mixer ? *(const volatile int*)(uintptr_t)(mixer + WAITING) : 0;
    return (double)(pieces < 0 ? 0 : pieces > 8 ? 8 : pieces) * AHEAD / 48000 + .015; // (and from her look to the mix, half a frame of the game's or so)
}
static EarsTurn turned_since(double late) {
    pthread_mutex_lock(&looks_lock);
    const double then = now() - late;
    EarsTurn by = {0};
    for (unsigned i = 0; i < LOOKS && i < looked; i++) {
        const unsigned k = (looked - 1 - i) % LOOKS;
        if (looks[k].at > then) continue;
        if (then - looks[k].at < .25) by.right = (float)remainder(newest.right - looks[k].right, 6.283185307179586), by.up = (float)(newest.up - looks[k].up); // (else the game looks by itself: a scene, a menu)
        break;
    }
    pthread_mutex_unlock(&looks_lock);
    return by;
}
typedef struct { int rate; uint16_t format; uint8_t channels, silence; uint16_t samples, pad; uint32_t size; void (*fill)(void*, uint8_t*, int); void* with; } Audio;
static Audio audio;
static int audio_quiet = 1;
static pthread_mutex_t audio_lock;
static AAudioStream* speaker(void) {
    AAudioStreamBuilder* b;
    AAudioStream* s = NULL;
    if (audio.format != 0x8120 && audio.format != 0x8010) return SAY("sound: format %#x is not played\n", audio.format), NULL;
    if (AAudio_createStreamBuilder(&b) != AAUDIO_OK) return NULL;
    AAudioStreamBuilder_setSampleRate(b, audio.rate), AAudioStreamBuilder_setChannelCount(b, audio.channels == EARS_IN ? 2 : audio.channels);
    AAudioStreamBuilder_setFormat(b, audio.format == 0x8120 ? AAUDIO_FORMAT_PCM_FLOAT : AAUDIO_FORMAT_PCM_I16);
    AAudioStreamBuilder_setPerformanceMode(b, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY), AAudioStreamBuilder_setUsage(b, AAUDIO_USAGE_GAME);
    const aaudio_result_t r = AAudioStreamBuilder_openStream(b, &s);
    AAudioStreamBuilder_delete(b);
    if (r != AAUDIO_OK) return SAY("sound: %s\n", AAudio_convertResultToText(r)), NULL;
    // What waits to be played: two of the game's own pieces, as each is made in one go.
    const int waits = AAudioStream_setBufferSizeInFrames(s, audio.samples * 2);
    AAudioStream_requestStart(s);
    SAY("sound: played, %d Hz, %d frames wait at most, bursts of %d\n", AAudioStream_getSampleRate(s), waits, AAudioStream_getFramesPerBurst(s));
    return s;
}
static void* player(void* none) {
    uint8_t* const to = malloc(audio.size);
    const int around = audio.channels == EARS_IN;
    float* const heard = malloc((size_t)audio.samples * 2 * sizeof *heard);
    int size = 0;
    float each[EARS_IN] = {0}, far = 0, nods = 0;
    double ears_took = 0, late = 0;
    setpriority(PRIO_PROCESS, (id_t)gettid(), -16);
    AAudioStream* out = speaker();
    double again = now() + 1, spent = 0, most = 0, said = now();
    int pieces = 0, gaps = 0;
    float loudest = 0;
    for (double at = now();;) {
        const double began = now();
        pthread_mutex_lock(&audio_lock);
        const int quiet = audio_quiet;
        if (!quiet) audio.fill(audio.with, to, (int)audio.size);
        pthread_mutex_unlock(&audio_lock);
        const double took = now() - began;
        if (!quiet && audio.format == 0x8120) for (uint32_t i = 0; i < audio.size / 4; i++) loudest = fmaxf(loudest, fabsf(((const float*)(const void*)to)[i]));
        if (around) for (uint32_t i = 0; i < audio.size / 4; i++) each[i % EARS_IN] = fmaxf(each[i % EARS_IN], fabsf(((const float*)(const void*)to)[i]));
        spent += took, most = took > most ? took : most, pieces++;
        // (the headset taken off: no frames, and no sound)
        if (quiet || (pad_said > 0 && began - pad_said > 2)) memset(to, 0, audio.size);
        if (around) {
            const int plain = !IS(spatial), most_singly = plain ? 0 : IS(singly);
            if (IS(ears_of) != size) ears_begin((float)(size = IS(ears_of)) / 100);
            room_goes(most_singly);
            const double start = now();
            late = waits();
            const EarsTurn by = turned_since(late);
            far = fmaxf(far, fabsf(by.right)), nods = fmaxf(nods, fabsf(by.up));
            ears_hear((const float*)(const void*)to, heard, audio.samples, by, (EarsWish){plain, most_singly ? (float)IS(walls_give) / 100 : 0});
            ears_took += now() - start;
        }
        if (out) {
            const aaudio_result_t r = AAudioStream_write(out, around ? (const void*)heard : to, audio.samples, 1000000000);
            if (r < 0) SAY("sound: %s\n", AAudio_convertResultToText(r)), AAudioStream_close(out), out = NULL, again = now() + .5, at = now();
        } else {
            at += (double)audio.samples / audio.rate;
            wait_for(at - now());
            if (now() - at > 1) at = now();
            if (now() > again) out = speaker(), again = now() + 2;
        }
        if (now() - said > 10) {
            const int missed = out ? AAudioStream_getXRunCount(out) : 0;
            SAY("sound: made in %.2f ms of %.2f, at most %.2f; loudest %.4f; %d gaps\n", spent * 1e3 / pieces, audio.samples * 1e3 / audio.rate, most * 1e3, (double)loudest, missed - gaps), loudest = 0;
            if (around) SAY("sound: %s; front %.3f %.3f, centre %.3f, low %.3f, back %.3f %.3f, sides %.3f %.3f; ears %.3f ms; mixed %.0f ms ago, turned by %.0f and nodded by %.0f degrees at most\n", !IS(spatial) ? "as for two speakers" : IS(singly) ? "all around" : "all around, flat",
                            (double)each[0], (double)each[1], (double)each[2], (double)each[3], (double)each[4], (double)each[5], (double)each[6], (double)each[7], ears_took * 1e3 / pieces, late * 1e3, (double)far * 57.29578, (double)nods * 57.29578);
            if (around) {
                const RoomSaid r = room_said();
                const EarsSaid e = ears_said();
                SAY("sound: in the room: %u blocks, %.3f ms of the mixer's time each, found for %.0f %%; %u sounds with a place, %u by themselves, %d at a time at most; %u above and %u below her, from %.0f to %.0f degrees up, heard from %.0f to %.0f; %.0f %% on the side they are; walls %.1f %.1f, %.1f up, %.1f down, %.1f %.1f m\n", r.blocks, r.took * 1e3 / (r.blocks ? r.blocks : 1), (double)e.found * 100, r.sounds, r.single, e.most, r.raised, r.lowered,
                    (double)r.down * 57.29578, (double)r.up * 57.29578, (double)e.down, (double)e.up, (double)r.sides * 100, (double)room_far(0), (double)room_far(1), (double)room_far(2), (double)room_far(3), (double)room_far(4), (double)room_far(5));
            }
            memset(each, 0, sizeof each), far = nods = 0, ears_took = 0;
            gaps = missed, spent = most = 0, pieces = 0, said = now();
        }
    }
    return none;
}
int SDL_OpenAudioDevice(const char* name, int in, const Audio* wanted, Audio* given, int may) {
    (void)name;
    if (in) return 0;
    audio = *wanted;
    if (player_speakers() == EARS_IN && audio.format == 0x8120 && may & 4) audio.channels = EARS_IN; // (4: it takes as many channels as there are)
    audio.size = (uint32_t)audio.samples * audio.channels * (audio.format & 0xff) / 8;
    if (given) *given = audio;
    pthread_mutexattr_t a;
    pthread_mutexattr_init(&a), pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&audio_lock, &a);
    SAY("sound: %d Hz, %d channels, format %#x, %d samples\n", audio.rate, audio.channels, audio.format, audio.samples);
    pthread_t t;
    if (audio.fill) pthread_create(&t, NULL, player, NULL);
    return 2;
}
void SDL_PauseAudioDevice(int d, int quiet) { (void)d; audio_quiet = quiet; }
void SDL_LockAudioDevice(int d) { (void)d; pthread_mutex_lock(&audio_lock); }
void SDL_UnlockAudioDevice(int d) { (void)d; pthread_mutex_unlock(&audio_lock); }

// From one number of channels and one rate to another, floats both; the buffer has room for `grows` times what is given.
typedef struct { int needed; uint16_t from, to; double step; float* at; int size, made, grows, pad; double ratio; int channels_in, channels_out, rate_in, rate_out; uint64_t unused[8]; int next; } Convert;
_Static_assert(offsetof(Convert, grows) == 32 && offsetof(Convert, channels_in) == 48, "SDL_AudioCVT");
int SDL_BuildAudioCVT(Convert* c, uint16_t from, uint8_t channels_in, int rate_in, uint16_t to, uint8_t channels_out, int rate_out) {
    if (from != 0x8120 || to != 0x8120) SAY("sound: from format %#x to %#x is not made here\n", from, to);
    SAY("sound: a source of %d channels, %d Hz, for %d and %d\n", channels_in, rate_in, channels_out, rate_out);
    c->needed = channels_in != channels_out || rate_in != rate_out;
    c->from = from, c->to = to, c->at = NULL, c->size = c->made = 0;
    c->channels_in = channels_in, c->channels_out = channels_out, c->rate_in = rate_in, c->rate_out = rate_out;
    c->ratio = (double)channels_out * rate_out / ((double)channels_in * rate_in);
    c->grows = c->ratio > 1 ? (int)ceil(c->ratio) : 1;
    return c->needed;
}
// How much of each of a source's channels goes to the left and to the right. 5.1: front left and right, centre, low, rear left and right.
static float share_of(int from, int channels, int to, int channels_out) {
    if (channels_out == EARS_IN) { // (four: the last two are behind her; six: at her sides)
        if (channels == 1) return to < 2 ? .7071f : 0;
        return (from + ((channels == 4 && from > 1) || (channels == 6 && from > 3) ? 2 : 0)) == to;
    }
    if (channels_out != 2 || channels <= 2) return channels == 1 || from % channels_out == to ? 1 : 0;
    static const float five_one[6][2] = {{.7f, 0}, {0, .7f}, {.5f, .5f}, {.35f, .35f}, {.5f, 0}, {0, .5f}};
    return from < 6 ? five_one[from][to] : from % 2 == to ? .5f : 0;
}
int SDL_ConvertAudio(Convert* c) {
    c->made = c->size;
    if (!c->needed) return 0;
    const int in = c->size / 4 / c->channels_in, out = (int)((int64_t)in * c->rate_out / c->rate_in);
    float* const was = malloc((size_t)c->size + 4);
    memcpy(was, c->at, (size_t)c->size);
    memset(c->at, 0, (size_t)(out * c->channels_out) * 4);
    for (int to = 0; to < c->channels_out; to++) for (int from = 0; from < c->channels_in; from++) {
        const float share = share_of(from, c->channels_in, to, c->channels_out);
        if (share > 0) for (int i = 0; i < out; i++) {
            const int64_t at = (int64_t)i * c->rate_in;
            const int k = (int)(at / c->rate_out), next = k + 1 < in ? k + 1 : k;
            const float part = (float)(at % c->rate_out) / (float)c->rate_out;
            c->at[i * c->channels_out + to] += share * (was[k * c->channels_in + from] * (1 - part) + was[next * c->channels_in + from] * part);
        }
    }
    free(was);
    c->made = out * c->channels_out * 4;
    return 0;
}

// ---- the rest of SDL: yes, no or none ----
#define ONE(name) int name(void) { return 1; }
#define ZERO(name) int name(void) { return 0; }
ZERO(SDL_Init) ZERO(SDL_InitSubSystem) ZERO(SDL_Quit) ZERO(SDL_QuitSubSystem) ZERO(SDL_DisableScreenSaver) ZERO(SDL_CloseAudioDevice)
ZERO(SDL_FreeCursor) ZERO(SDL_SetCursor) ZERO(SDL_ShowCursor) ZERO(SDL_SetRelativeMouseMode) ZERO(SDL_WarpMouseInWindow) ZERO(SDL_SetWindowIcon) ZERO(SDL_SetWindowGrab) ZERO(SDL_SetWindowPosition)
ZERO(SDL_RestoreWindow) ZERO(SDL_MinimizeWindow) ZERO(SDL_MaximizeWindow) ZERO(SDL_StartTextInput) ZERO(SDL_StopTextInput)
ZERO(SDL_JoystickClose) ZERO(SDL_GameControllerClose) 

ZERO(SDL_HapticOpenFromJoystick) ZERO(SDL_HapticClose) ZERO(SDL_HapticDestroyEffect) ZERO(SDL_HapticNewEffect) ZERO(SDL_HapticQuery) ZERO(SDL_HapticRunEffect) ZERO(SDL_HapticUpdateEffect)
ONE(SDL_HasMMX) ONE(SDL_HasSSE) ONE(SDL_HasSSE2) ONE(SDL_HasSSE3) ONE(SDL_HasRDTSC) ZERO(SDL_Has3DNow)
uint32_t SDL_WasInit(uint32_t what) { return what ? what : 0x7231; }
// One controller, there from the start: what the app that hosts the game says of it (player_pad), or the key script's "Stick".
// Axes and buttons are numbered as in SDL 2 and 3 alike.
typedef struct { uint64_t a, b; } Guid;
static int pad_there(void) { static int is = -1; if (is < 0) is = getenv("ISO_PAD") != NULL; return is; }
int SDL_NumJoysticks(void) { return pad_there(); }
int SDL_IsGameController(int i) { return i == 0 && pad_there(); }
void* SDL_JoystickOpen(int i) { return i == 0 && pad_there() ? pad_axes : NULL; }
void* SDL_GameControllerOpen(int i) { return SDL_JoystickOpen(i); }
void* SDL_GameControllerGetJoystick(void* c) { return c; }
int SDL_GameControllerGetAttached(void* c) { return c != NULL; }
int SDL_JoystickInstanceID(void* j) { return j ? 0 : -1; }
const char* SDL_GameControllerName(void* c) { return c ? "Xbox 360 Controller" : NULL; }
static int16_t pushed(int axis) { return __atomic_load_n(&pad_axes[axis], __ATOMIC_RELAXED); }
int16_t SDL_GameControllerGetAxis(void* c, int axis) { return c && axis >= 0 && axis < 6 && !(axis < 2 && menu_listens()) ? pushed(axis) : 0; }
uint8_t SDL_GameControllerGetButton(void* c, int button) {
    static MenuStick stick; // (in a menu the left stick is the D-pad)
    if (!c || button < 0 || button >= 15) return 0;
    const uint32_t own = __atomic_load_n(&pad_buttons, __ATOMIC_RELAXED);
    return (own | (button >= 11 ? menu_stick(&stick, menu_listens(), pushed(0), pushed(1)) : 0)) >> button & 1;
}
Guid SDL_JoystickGetGUID(void* j) { return j ? (Guid){0x0000028e0000045eull, 1} : (Guid){0, 0}; }
void SDL_JoystickGetGUIDString(Guid g, char* to, int size) { snprintf(to, (size_t)size, "%016lx%016lx", (unsigned long)g.a, (unsigned long)g.b); }
int SDL_GameControllerAddMappingsFromRW(Rw* r, int close) { if (r && close) r->close(r); return 0; }
void SDL_GetVersion(uint8_t* to) { to[0] = 2, to[1] = 0, to[2] = 3; }
int SDL_GetPowerInfo(int* seconds, int* percent) { if (seconds) *seconds = -1; if (percent) *percent = -1; return 2; }
int SDL_GetCPUCount(void) { if (getenv("ISO_CPUS")) return atoi(getenv("ISO_CPUS")); return (int)sysconf(_SC_NPROCESSORS_ONLN); }
void* SDL_memset(void* to, int v, size_t n) { return memset(to, v, n); }

// ---- the system's fonts: Android's own, whichever is asked for (the game does not expect none); no network ----
static char a_thing;
ONE(FcInit) ONE(FcConfigSubstitute) ZERO(FcDefaultSubstitute) ZERO(FcPatternDestroy) ONE(FcPatternAddInteger) ONE(FcPatternAddString)
void* FcPatternCreate(void) { return &a_thing; }
void* FcNameParse(const char* name) { (void)name; return &a_thing; }
void* FcFontMatch(void* c, void* p, int* r) { (void)c, (void)p; if (r) *r = 0; return &a_thing; }
int FcPatternGetString(void* p, const char* what, int n, char** to) { (void)p; static char file[] = "/system/fonts/Roboto-Regular.ttf", family[] = "Roboto"; *to = !strcmp(what, "file") ? file : family; return n != 0; }
enum { REFUSED = 7 };
typedef struct { int what; void* easy; union { void* any; int result; } data; } Message;
static void* waiting[64];
static unsigned waiting_count;
ZERO(curl_global_init) ZERO(curl_global_cleanup) ZERO(curl_easy_setopt) ZERO(curl_easy_reset) ZERO(curl_multi_cleanup) ZERO(curl_multi_remove_handle) ZERO(curl_slist_free_all)
void* curl_easy_init(void) { return calloc(1, 64); }
void curl_easy_cleanup(void* e) { free(e); }
int curl_easy_perform(void* e) { (void)e; return REFUSED; }
int curl_easy_getinfo(void* e, int what, void* to) { (void)e; if ((what & 0xf00000) == 0x200000) *(long*)to = 0; else *(void**)to = NULL; return 0; }
void* curl_multi_init(void) { return &a_thing; }
int curl_multi_add_handle(void* m, void* e) { (void)m; pthread_mutex_lock(&lock); if (waiting_count < 64) waiting[waiting_count++] = e; pthread_mutex_unlock(&lock); return 0; }
int curl_multi_perform(void* m, int* running) { (void)m; *running = 0; return 0; }
int curl_multi_timeout(void* m, long* ms) { (void)m; *ms = 100; return 0; }
int curl_multi_fdset(void* m, void* r, void* w, void* x, int* most) { (void)m, (void)r, (void)w, (void)x; *most = -1; return 0; }
Message* curl_multi_info_read(void* m, int* left) { // each is refused at once
    static __thread Message one;
    (void)m;
    pthread_mutex_lock(&lock);
    Message* const is = waiting_count ? &one : NULL;
    if (is) one.what = 1, one.easy = waiting[--waiting_count], one.data.result = REFUSED;
    if (left) *left = (int)waiting_count;
    pthread_mutex_unlock(&lock);
    return is;
}
typedef struct List { char* text; struct List* next; } List;
List* curl_slist_append(List* l, const char* text) { List* const n = malloc(sizeof *n); *n = (List){strdup(text), NULL}; if (!l) return n; List* e = l; while (e->next) e = e->next; e->next = n; return l; }

// ---- OpenGL: a card that draws nothing ----
static int gl_says;
static uint64_t gl_nothing(void) { return 0; }
static uint32_t gl_next = 1;
static void gl_gen(int n, uint32_t* to) { for (int i = 0; i < n; i++) to[i] = __atomic_fetch_add(&gl_next, 1, __ATOMIC_RELAXED); }
static void gl_create(uint32_t target, int n, uint32_t* to) { (void)target; gl_gen(n, to); }
static uint32_t gl_new(void) { return __atomic_fetch_add(&gl_next, 1, __ATOMIC_RELAXED); }
static int gl_yes(void) { return 1; }
static const char* const extensions[] = {"GL_ARB_buffer_storage", "GL_ARB_clear_buffer_object", "GL_ARB_clear_texture", "GL_ARB_clip_control", "GL_ARB_compute_shader", "GL_ARB_copy_buffer", "GL_ARB_copy_image", "GL_ARB_debug_output",
    "GL_ARB_depth_buffer_float", "GL_ARB_depth_clamp", "GL_ARB_direct_state_access", "GL_ARB_draw_buffers", "GL_ARB_draw_buffers_blend", "GL_ARB_draw_elements_base_vertex", "GL_ARB_draw_indirect", "GL_ARB_draw_instanced",
    "GL_ARB_explicit_attrib_location", "GL_ARB_explicit_uniform_location", "GL_ARB_fragment_program", "GL_ARB_fragment_shader", "GL_ARB_framebuffer_object", "GL_ARB_framebuffer_sRGB", "GL_ARB_geometry_shader4", "GL_ARB_gpu_shader5",
    "GL_ARB_half_float_vertex", "GL_ARB_instanced_arrays", "GL_ARB_internalformat_query", "GL_ARB_internalformat_query2", "GL_ARB_map_buffer_range", "GL_ARB_multisample", "GL_ARB_occlusion_query", "GL_ARB_occlusion_query2",
    "GL_ARB_pixel_buffer_object", "GL_ARB_program_interface_query", "GL_ARB_provoking_vertex", "GL_ARB_sampler_objects", "GL_ARB_seamless_cube_map", "GL_ARB_separate_shader_objects", "GL_ARB_shader_atomic_counters",
    "GL_ARB_shader_bit_encoding", "GL_ARB_shader_image_load_store", "GL_ARB_shader_objects", "GL_ARB_shader_storage_buffer_object", "GL_ARB_shading_language_420pack", "GL_ARB_stencil_texturing", "GL_ARB_sync",
    "GL_ARB_tessellation_shader", "GL_ARB_texture_buffer_object", "GL_ARB_texture_buffer_range", "GL_ARB_texture_compression", "GL_ARB_texture_compression_bptc", "GL_ARB_texture_cube_map", "GL_ARB_texture_cube_map_array",
    "GL_ARB_texture_float", "GL_ARB_texture_gather", "GL_ARB_texture_multisample", "GL_ARB_texture_non_power_of_two", "GL_ARB_texture_rg", "GL_ARB_texture_storage", "GL_ARB_texture_storage_multisample", "GL_ARB_texture_swizzle",
    "GL_ARB_texture_view", "GL_ARB_timer_query", "GL_ARB_uniform_buffer_object", "GL_ARB_vertex_array_bgra", "GL_ARB_vertex_array_object", "GL_ARB_vertex_attrib_binding", "GL_ARB_vertex_buffer_object", "GL_ARB_vertex_program",
    "GL_ARB_vertex_shader", "GL_ARB_viewport_array", "GL_EXT_bindable_uniform", "GL_EXT_draw_buffers2", "GL_EXT_framebuffer_blit", "GL_EXT_framebuffer_multisample", "GL_EXT_framebuffer_object", "GL_EXT_framebuffer_sRGB",
    "GL_EXT_gpu_shader4", "GL_EXT_packed_depth_stencil", "GL_EXT_packed_float", "GL_EXT_provoking_vertex", "GL_EXT_texture_array", "GL_EXT_texture_buffer_object", "GL_EXT_texture_compression_rgtc", "GL_EXT_texture_compression_s3tc",
    "GL_EXT_texture_filter_anisotropic", "GL_EXT_texture_integer", "GL_EXT_texture_shared_exponent", "GL_EXT_texture_sRGB", "GL_EXT_texture_sRGB_decode", "GL_EXT_timer_query", "GL_KHR_debug"};
enum { EXTENSIONS = sizeof extensions / sizeof *extensions };
static const char* gl_string(uint32_t what) {
    static char all[8192];
    if (what == 0x1F00) return "NVIDIA Corporation";
    if (what == 0x1F01) return "NVIDIA GeForce RTX 3060 Ti/PCIe/SSE2"; // (so that the game goes the same ways as on the PC)
    if (what == 0x1F02) return "4.6.0 NVIDIA 580.00";
    if (what == 0x8B8C) return "4.60 NVIDIA";
    if (what == 0x1F03) { if (!*all) { size_t n = 0; for (int i = 0; i < EXTENSIONS; i++) n += (size_t)snprintf(all + n, sizeof all - n, "%s ", extensions[i]); } return all; }
    return "";
}
static const char* gl_stringi(uint32_t what, uint32_t n) { return what == 0x1F03 && n < EXTENSIONS ? extensions[n] : ""; }
static int64_t gl_number(uint32_t what) {
    switch (what) {
    case 0x821B: return 4;     case 0x821C: return 6;     case 0x821D: return EXTENSIONS; case 0x9126: return 2; // its version, extensions, profile
    case 0x0D33: return 32768; case 0x8073: return 16384; case 0x851C: return 32768;      case 0x88FF: return 2048;  // sizes of textures
    case 0x8872: return 32;    case 0x8B4C: return 32;    case 0x8B4D: return 192;        case 0x8871: return 8;     // how many of them
    case 0x8C29: return 32;    case 0x8C2B: return 134217728; case 0x84E8: return 32768;  case 0x80E9: return 1048576; case 0x80E8: return 1048576;
    case 0x8869: return 16;    case 0x8B49: return 4096;  case 0x8B4A: return 4096;       case 0x8B4B: return 124;   // vertices, uniforms
    case 0x8824: return 8;     case 0x8CDF: return 8;     case 0x8D57: return 32;         case 0x88FC: return 1;
    case 0x8A2B: case 0x8A2C: case 0x8A2D: return 14;     case 0x8A2E: return 84;         case 0x8A2F: return 84;    // uniform blocks
    case 0x8A30: return 65536; case 0x8A34: return 256;   case 0x90DF: return 32;         case 0x919F: return 16;
    case 0x90DD: case 0x90D6: case 0x90DA: case 0x90DB: return 16; case 0x90DE: return 134217728; case 0x90DC: return 96;
    case 0x825B: return 16;    case 0x0D3A: return 32768; case 0x0D32: return 8;          case 0x90BC: return 64;    case 0x821A: return 0;
    case 0x8CDD: return 0x8CD5; case 0x910E: case 0x910F: case 0x9110: return 32;
    case 0x84E0: return 0x84C0; case 0x0BA2: case 0x0C10: return 0; case 0x80A9: case 0x80A8: return 0; case 0x0D55: return 8; case 0x0D56: return 24; case 0x0D57: return 8;
    }
    switch (what) { // more limits: bindings of vertices, what stages pass on, units of tessellation and compute
    case 0x82DA: return 16;    case 0x82D9: return 2047;  case 0x82E5: return 2048;       case 0x84FD: return 15;
    case 0x8DDF: case 0x8E7F: case 0x8E80: case 0x8263: return 2048;                      case 0x8E81: case 0x8E82: case 0x91BC: return 32;
    case 0x9122: case 0x9124: case 0x9125: return 128;    case 0x8C8B: return 4;          case 0x92D1: case 0x92DC: case 0x8F38: return 8;
    case 0x8CA6: case 0x8CAA: return 0; // what is drawn to and read from: the window's
    }
    if (gl_says) SAY("gl: what is %#x?\n", what);
    return 0;
}
static void gl_integer(uint32_t what, int32_t* to) { if (ui_number(what, to)) return; *to = (int32_t)gl_number(what); if (what == 0x0D3A) to[1] = to[0]; if (what == 0x0BA2 || what == 0x0C10) to[1] = 0, to[2] = WIDTH, to[3] = HEIGHT; }
static void gl_integer64(uint32_t what, int64_t* to) { *to = gl_number(what); }
static void gl_float(uint32_t what, float* to) { if (what == 0x84FF) *to = 16; else if (what == 0x84FD) *to = 15; else if (what == 0x846D || what == 0x846E || what == 0x0B12 || what == 0x0B22) to[0] = 1, to[1] = 64; else *to = (float)gl_number(what); }
static void gl_about_shader(uint32_t it, uint32_t what, int32_t* to) { (void)it; *to = what == 0x8B81 || what == 0x8B82 || what == 0x8B83; }
static void gl_about_block(uint32_t it, uint32_t block, uint32_t what, int32_t* to) { (void)it, (void)block; *to = what == 0x8A40 ? 16384 : 0; }
static void gl_about_query(uint32_t it, uint32_t what, uint32_t* to) { (void)it; *to = 1; (void)what; }
static void gl_about_query64(uint32_t it, uint32_t what, uint64_t* to) { (void)it; *to = what == 0x8867; }
static void gl_about_target(uint32_t target, uint32_t what, int32_t* to) { (void)target; *to = what == 0x8864 ? 64 : 0; }
static void gl_about_attachment(uint32_t target, uint32_t at, uint32_t what, int32_t* to) { (void)target, (void)at; *to = what == 0x8CD0 ? 0x8218 : what == 0x8216 ? 24 : what == 0x8217 ? 8 : what >= 0x8212 && what <= 0x8215 ? 8 : what == 0x8211 ? 0x8C17 : 0x2601; }
static void gl_about_sync(void* s, uint32_t what, int room, int* length, int32_t* to) { (void)s, (void)room; if (length) *length = 1; *to = what == 0x9114 ? 0x9119 : 0; }
static uint32_t gl_status(void) { return 0x8CD5; }
static uint32_t gl_waited(void) { return 0x911A; }
static void* gl_fence(void) { return &a_thing; }
static int gl_place(void) { static int next; return __atomic_fetch_add(&next, 1, __ATOMIC_RELAXED) & 1023; }
static uint32_t gl_block(void) { return (uint32_t)gl_place() % 14; }
static void gl_log(uint32_t it, int room, int* length, char* to) { (void)it; if (length) *length = 0; if (room && to) *to = 0; }
// Buffers have memory: the game writes into them.
enum { BUFFERS = 1 << 18 };
static struct { void* at; size_t size; } buffers[BUFFERS];
static __thread uint32_t bound[64];
static uint32_t* slot(uint32_t target) { return &bound[(target ^ target >> 5) & 63]; }
void gl_bind(uint32_t target, uint32_t it) { *slot(target) = it; }
static void gl_bind_base(uint32_t target, uint32_t n, uint32_t it) { *slot(target) = it; ui_bind_block(target, n, it, 0); }
static void gl_bind_range(uint32_t target, uint32_t n, uint32_t it, intptr_t at, intptr_t size) { (void)size; *slot(target) = it; ui_bind_block(target, n, it, (uint64_t)at); }
static void* memory(uint32_t it, size_t size) {
    if (it >= BUFFERS) { static int once; if (!once++) SAY("too many buffers\n"); it = 0; }
    if (buffers[it].size < size) { free(buffers[it].at); buffers[it].at = calloc(1, size + 4096); buffers[it].size = size; }
    return buffers[it].at;
}
void* gl_memory(uint32_t it, size_t size) { return memory(it, size); }
uint32_t gl_bound(uint32_t target) { return *slot(target); }
// Buffers' names come back: the game makes and deletes some every frame.
static uint32_t spare[4096];
static int spares;
static void gl_new_buffers(int n, uint32_t* to) { for (int i = 0; i < n; i++) if (spares) to[i] = spare[--spares]; else gl_gen(1, to + i); }
static void gl_delete_buffers(int n, const uint32_t* them) {
    for (int i = 0; i < n; i++) {
        const uint32_t it = them[i];
        if (!it || it >= BUFFERS) continue;
        free(buffers[it].at), buffers[it].at = NULL, buffers[it].size = 0;
        for (int k = 0; k < 64; k++) if (bound[k] == it) bound[k] = 0;
        if (spares < (int)(sizeof spare / sizeof *spare)) spare[spares++] = it;
    }
}
static void gl_data(uint32_t target, size_t size, const void* from, uint32_t use) { (void)use; void* const to = memory(*slot(target), size); if (from) memcpy(to, from, size); }
static void gl_named_data(uint32_t it, size_t size, const void* from, uint32_t use) { (void)use; void* const to = memory(it, size); if (from) memcpy(to, from, size); }
static void* gl_map_range(uint32_t target, size_t at, size_t size, uint32_t how) { (void)how; return (uint8_t*)memory(*slot(target), at + size) + at; }
static void* gl_map(uint32_t target, uint32_t how) { (void)how; return memory(*slot(target), 1); }
static void* gl_map_named(uint32_t it, size_t at, size_t size, uint32_t how) { (void)how; return (uint8_t*)memory(it, at + size) + at; }
static void gl_sub(uint32_t target, size_t at, size_t size, const void* from) { memcpy((uint8_t*)memory(*slot(target), at + size) + at, from, size); }
static void gl_named_sub(uint32_t it, size_t at, size_t size, const void* from) { memcpy((uint8_t*)memory(it, at + size) + at, from, size); }

static void* gl_here(const char* name) {
    void* const interface = ui_find(name);
    if (interface) return interface;
    static const struct { const char* name; void* here; } gl[] = {
#define F(name, here) {name, (void*)(here)}
        F("glGetString", gl_string), F("glGetStringi", gl_stringi), F("glGetIntegerv", gl_integer), F("glGetInteger64v", gl_integer64), F("glGetFloatv", gl_float),
        F("glCreateShader", gl_new), F("glCreateProgram", gl_new), F("glCreateShaderObjectARB", gl_new), F("glCreateProgramObjectARB", gl_new), F("glCreateTextures", gl_create), F("glCreateQueries", gl_create),
        F("glGetShaderiv", gl_about_shader), F("glGetProgramiv", gl_about_shader), F("glGetObjectParameterivARB", gl_about_shader), F("glGetProgramivARB", gl_about_target), F("glGetShaderInfoLog", gl_log), F("glGetProgramInfoLog", gl_log),
        F("glGetAttribLocation", gl_place), F("glGetProgramResourceIndex", gl_block), F("glGetActiveUniformBlockiv", gl_about_block),
        F("glGetQueryiv", gl_about_target), F("glGetQueryObjectiv", gl_about_query), F("glGetQueryObjectuiv", gl_about_query), F("glGetQueryObjectui64v", gl_about_query64), F("glGetQueryObjecti64v", gl_about_query64),
        F("glGetFramebufferAttachmentParameteriv", gl_about_attachment), F("glCheckFramebufferStatus", gl_status), F("glCheckNamedFramebufferStatus", gl_status), F("glFenceSync", gl_fence), F("glClientWaitSync", gl_waited), F("glGetSynciv", gl_about_sync),
        F("glBindBuffer", gl_bind), F("glBindBufferBase", gl_bind_base), F("glBindBufferRange", gl_bind_range), F("glGenBuffers", gl_new_buffers), F("glCreateBuffers", gl_new_buffers), F("glDeleteBuffers", gl_delete_buffers), F("glBufferData", gl_data), F("glBufferStorage", gl_data), F("glNamedBufferData", gl_named_data), F("glNamedBufferStorage", gl_named_data),
        F("glMapBufferRange", gl_map_range), F("glMapBuffer", gl_map), F("glMapNamedBufferRange", gl_map_named), F("glUnmapBuffer", gl_yes), F("glUnmapNamedBuffer", gl_yes), F("glBufferSubData", gl_sub), F("glNamedBufferSubData", gl_named_sub),
        F("glIsBuffer", gl_yes), F("glIsTexture", gl_yes), F("glIsProgram", gl_yes), F("glIsShader", gl_yes),
#undef F
    };
    gl_says = getenv("ISO_GL") != NULL;
    for (unsigned i = 0; i < sizeof gl / sizeof *gl; i++) if (!strcmp(gl[i].name, name)) return gl[i].here;
    if (!strncmp(name, "glGen", 5) && strncmp(name, "glGenerate", 10)) return (void*)gl_gen;
    if (gl_says && !strncmp(name, "glGet", 5)) SAY("gl: %s has no answer\n", name);
    return (void*)gl_nothing;
}
// ISO_GL_TRACE=<file>, ISO_GL_AT="70 150": what the game asks of OpenGL in two frames from each of those seconds on (a call a line:
// its name, eight whole arguments, four floats, four from the stack), and at all times its shaders and what makes up programs.
enum { TRACED = 4096 };
static struct { const char* name; void* to; int kind; } traced[TRACED];
static unsigned traced_count;
static FILE* trace;
static int tracing; // frames left
extern const char gl_stubs[];
__asm__(".text\n.p2align 4\ngl_stubs:\n.set n, 0\n.rept 4096\nmovz w16, #n\nb gl_stub\n.set n, n + 1\n.endr\n"
        "gl_stub:\nstp x29, x30, [sp, #-224]!\nmov x29, sp\nstp x0, x1, [sp, #16]\nstp x2, x3, [sp, #32]\nstp x4, x5, [sp, #48]\nstp x6, x7, [sp, #64]\n"
        "stp q0, q1, [sp, #80]\nstp q2, q3, [sp, #112]\nstp q4, q5, [sp, #144]\nstp q6, q7, [sp, #176]\nstr x8, [sp, #208]\nmov w0, w16\nmov x1, sp\nbl gl_traced\nmov x16, x0\n"
        "ldp q0, q1, [sp, #80]\nldp q2, q3, [sp, #112]\nldp q4, q5, [sp, #144]\nldp q6, q7, [sp, #176]\nldr x8, [sp, #208]\n"
        "ldp x0, x1, [sp, #16]\nldp x2, x3, [sp, #32]\nldp x4, x5, [sp, #48]\nldp x6, x7, [sp, #64]\nldp x29, x30, [sp], #224\nbr x16\n");
__attribute__((used, visibility("hidden"))) void* gl_traced(uint32_t n, const uint64_t* saved) {
    const uint64_t* const a = saved + 2;
    if (traced[n].kind == 1) { // glShaderSource
        const char* const* const text = (const char* const*)(uintptr_t)a[2];
        const int32_t* const length = (const int32_t*)(uintptr_t)a[3];
        fprintf(trace, "shader %u\n", (unsigned)a[0]);
        for (int i = 0; i < (int)a[1]; i++) fwrite(text[i], 1, length && length[i] >= 0 ? (size_t)length[i] : strlen(text[i]), trace);
        fprintf(trace, "\nend of shader\n");
    } else if (tracing || traced[n].kind == 2) {
        fprintf(trace, "%s", traced[n].name);
        if (!tracing) fprintf(trace, "@%d t%u u%u", gettid(), *slot(0x0DE1), *slot(0x88EC));
        for (int i = 0; i < 8; i++) fprintf(trace, " %lx", (unsigned long)a[i]);
        for (int i = 0; i < 4; i++) fprintf(trace, " %g", (double)*(const float*)(saved + 10 + 2 * i));
        for (int i = 0; i < 4; i++) fprintf(trace, " %lx", (unsigned long)saved[28 + i]);
        fputc('\n', trace);
    }
    return traced[n].to;
}
static void trace_frame(void) {
    static double next;
    static char* rest;
    if (!trace) return;
    if (!rest) rest = strdup(getenv("ISO_GL_AT") ? getenv("ISO_GL_AT") : "0"), next = strtod(rest, &rest);
    if (tracing) { fprintf(trace, "frame ended\n"); if (!--tracing) next = *rest ? strtod(rest, &rest) : 1e9, fflush(trace); }
    else if (now() >= next) tracing = 2, fprintf(trace, "frame at %.1f s\n", now());
}
void* SDL_GL_GetProcAddress(const char* name) {
    void* const to = gl_here(name);
    if (!trace && getenv("ISO_GL_TRACE") && !(trace = fopen(getenv("ISO_GL_TRACE"), "w"))) SAY("no %s\n", getenv("ISO_GL_TRACE"));
    unsigned n = TRACED;
    if (trace) { // (the game looks all of them up again for each context: one stub a name)
        static struct { const char* name; unsigned n; } known[2 * TRACED];
        unsigned h = 5381;
        for (const char* c = name; *c; c++) h = h * 33 + (uint8_t)*c;
        for (h %= 2 * TRACED; known[h].name && strcmp(known[h].name, name); h = (h + 1) % (2 * TRACED)) {}
        if (known[h].name) return (void*)(uintptr_t)(gl_stubs + 8 * known[h].n);
        if (traced_count < TRACED) known[h].name = strdup(name), known[h].n = n = traced_count++;
    }
    if (n >= TRACED) return to;
    traced[n].name = strdup(name), traced[n].to = to;
    traced[n].kind = !strcmp(name, "glShaderSource") ? 1 : !strcmp(name, "glAttachShader") || !strcmp(name, "glLinkProgram") || !strcmp(name, "glBindAttribLocation") || !strncmp(name, "glTex", 5) || strstr(name, "Vertex") || !strncmp(name, "glCompressedTex", 15)
        || !strncmp(name, "glUniformBlock", 14) || !strncmp(name, "glUniform1i", 11) || !strncmp(name, "glSampler", 9) || !strncmp(name, "glCreateTex", 11) || !strncmp(name, "glPixelStore", 12) ? 2 : 0;
    return (void*)(uintptr_t)(gl_stubs + 8 * n);
}
void* SDL_GL_CreateContext(void* w) { (void)w; return calloc(1, 64); }
ZERO(SDL_GL_DeleteContext) ZERO(SDL_GL_MakeCurrent) ZERO(SDL_GL_SetAttribute) ZERO(SDL_GL_SetSwapInterval)

// ---- a frame: every five seconds how many, and what CPU time each thread took of one ----
typedef struct { int id; char name[20]; double used; } Used;
static double clock_of(int id) { // its CPU time, from the scheduler
    char path[64];
    unsigned long long ns = 0;
    snprintf(path, sizeof path, "/proc/self/task/%d/schedstat", id);
    FILE* const f = fopen(path, "r");
    if (f) { if (fscanf(f, "%llu", &ns) != 1) ns = 0; fclose(f); }
    return (double)ns * 1e-6;
}
static void report(int frames, double seconds) {
    static Used before[256];
    static int count;
    Used is[256];
    int n = 0;
    DIR* const d = opendir("/proc/self/task");
    for (struct dirent* e; d && n < 256 && (e = readdir(d));) {
        if (e->d_name[0] == '.') continue;
        is[n].id = atoi(e->d_name);
        char path[64];
        snprintf(path, sizeof path, "/proc/self/task/%d/comm", is[n].id);
        FILE* const f = fopen(path, "r");
        if (!f || !fgets(is[n].name, sizeof is[n].name, f)) strcpy(is[n].name, "?");
        if (f) fclose(f);
        is[n].name[strcspn(is[n].name, "\n")] = 0;
        is[n].used = clock_of(is[n].id), n++;
    }
    if (d) closedir(d);
    char line[2048];
    int at = snprintf(line, sizeof line, "player: %.1f s: %d frames, %.2f ms each; CPU ms a frame:", now(), frames, seconds * 1e3 / frames);
    double all = 0;
    for (int i = 0; i < n; i++) {
        double was = 0;
        for (int k = 0; k < count; k++) if (before[k].id == is[i].id) was = before[k].used;
        const double ms = (is[i].used - was) / frames;
        all += ms;
        if (ms >= .05 && at < 1900) at += snprintf(line + at, sizeof line - (size_t)at, " %s:%d=%.2f", is[i].name, is[i].id, ms);
    }
    dprintf(2, "%s; all %.2f\n", line, all);
    memcpy(before, is, sizeof is), count = n;
}
static _Atomic double pace = -1; // seconds between two of the game's frames at the least; below 0: as ISO_FPS says
__attribute__((visibility("default"))) void player_pace(double frames) { pace = frames > 0 ? 1 / frames : 0; }
// The headset says when a frame begins (own_view.c's own_wait): the next one swapped is held to nothing. Held to 25 ms, a game that was late by one could make up less than 3 ms a frame.
static _Atomic int led;
__attribute__((visibility("default"))) void player_led(void) { led = getenv("ISO_HELD") == NULL; }
void SDL_GL_SwapWindow(void* w) {
    (void)w;
    trace_frame();
    static double began, last;
    static int frames;
    if (pace < 0) { const char* const is = getenv("ISO_FPS"); player_pace(is ? atof(is) : 0); }
    const double least = pace;
    if (!led && least > 0) wait_for(last + least - now());
    led = 0;
    last = now();
    if (began == 0) began = last;
    frames++;
    if (last - began >= 5) { report(frames, last - began); began = last, frames = 0; }
}
