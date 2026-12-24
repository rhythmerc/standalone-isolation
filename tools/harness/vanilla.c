// vanilla.so, preloaded into the player's own, unchanged game: pictures from its renderer at places we choose (tools/harness/run.sh).
// It works in the running game's memory alone, and only if the binary is the build whose addresses these are.
//   VANILLA_OUT=<folder>       pictures (<name>.ppm), what the game's view was (<name>.txt), and log.txt
//   VANILLA_POSES=<file>       a line a picture: name x y z heading pitch [seconds to wait there]; degrees, as our viewer's
//   VANILLA_OPTIONS="a=b c"    the game's own developer options (level, skip_frontend, no_ui, ...): their lookup is empty in this
//                              build, and is answered from here
//   VANILLA_FOV=<degrees>      up and down
//   VANILLA_SETTLE=<seconds>   from when the level is there to the first place
//   VANILLA_FREEZE=0           the game's time goes on as a picture is taken
//   VANILLA_DEADLINE=<seconds> it ends by then, whatever it has
//   VANILLA_EVERY=<seconds>    a picture on the way, too (way_NN.ppm)
// It ends the game by itself, never from outside: the thread that draws waits until the graphics card has nothing left to do, and leaves.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <link.h>
#include <math.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

// docs/SCENE.md; and: OPTION looks an option up (nothing but "return 0" here), VIEW_OUT makes the renderer's camera of the one in use,
// called at the two places below. In the camera manager +0x378 is a free camera and +0x3BD puts it in use.
enum { GAME = 0x4024F60, STATE = 0x4024F40, WORLD = 0x4468320, LEVEL = 0x402CCE0, OPTION = 0xB98E90, VIEW_OUT = 0xD2D020, VIEW_CALL = 0xBF9978, VIEW_JUMP = 0xD2E279, TONE = 0x383D930, SET_STATE = 0xBCD6A0, CLEAR_STATE = 0xBCD750 };
#define AT(type, address) (*(type*)(uintptr_t)(address))
static const uint8_t build[20] = {0x4b, 0xa5, 0x2f, 0x69, 0xa9, 0x16, 0x6d, 0xed, 0xb0, 0x39, 0xc7, 0x05, 0xb7, 0x30, 0x0a, 0x94, 0x17, 0xa8, 0xa5, 0xf2};

typedef struct { char name[64]; float at[3], heading, pitch, wait; } Pose;
static Pose poses[256];
static int count;
static volatile int now_at = -1; // the pose the camera is held at
static float field = 70;
static const char* folder;
static FILE* out;
static double began;
static volatile double last_swap;
static volatile long swaps;
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
static double number(const char* name, double other) { const char* v = getenv(name); return v && *v ? atof(v) : other; }
static void say(const char* f, ...) {
    va_list a;
    va_start(a, f);
    if (out) fprintf(out, "%7.2f ", now() - began), vfprintf(out, f, a), fputc('\n', out), fflush(out);
    va_end(a);
}

// ---- the game's options ----
static const char* option(const char* name) {
    static char kept[1024], *at[32];
    static int n = -1;
    if (n < 0) {
        n = 0;
        snprintf(kept, sizeof kept, "%s", getenv("VANILLA_OPTIONS") ? getenv("VANILLA_OPTIONS") : "");
        for (char *rest = NULL, *w = strtok_r(kept, " ", &rest); w && n < 32; w = strtok_r(NULL, " ", &rest)) at[n++] = w;
    }
    const size_t l = strlen(name);
    for (int i = 0; i < n; i++)
        if (!strncasecmp(at[i], name, l) && (!at[i][l] || at[i][l] == '=')) { say("option %s", at[i]); return at[i][l] ? at[i] + l + 1 : at[i] + l; }
    return NULL;
}

// ---- its camera ----
static void view_out(uint64_t manager) {
    const uint64_t camera = AT(uint64_t, manager + 0x378), used = AT(uint64_t, manager + 0x348);
    const int i = now_at;
    if (i >= 0 && camera) {
        const Pose* const p = &poses[i];
        const float h = p->heading * 0.00872665f, t = -p->pitch * 0.00872665f; // (halves, in radians)
        memcpy((void*)(uintptr_t)(camera + 0x40), p->at, 12);
        AT(float, camera + 0x30) = cosf(h) * sinf(t);
        AT(float, camera + 0x34) = sinf(h) * cosf(t);
        AT(float, camera + 0x38) = -sinf(h) * sinf(t);
        AT(float, camera + 0x3C) = cosf(h) * cosf(t);
        AT(float, camera + 0x4C) = field;
        if (used) AT(uint64_t, camera + 0x50) = AT(uint64_t, used + 0x50); // near and far
        AT(uint8_t, manager + 0x3BD) = 1;
    }
    ((void (*)(uint64_t))(uintptr_t)VIEW_OUT)(manager);
}
static uint64_t main_view(void) {
    const uint64_t views = AT(uint64_t, WORLD + 0xF2B0);
    for (int i = 0; views && i < AT(uint8_t, views + 0x110); i++) {
        const uint64_t v = AT(uint64_t, views + 0x10 + 8 * (uint64_t)i);
        if ((AT(uint8_t, v + 0x393) & 0x90) == 0x90) return v;
    }
    return 0;
}
static uint64_t player(void) {
    const uint64_t game = AT(uint64_t, GAME), all = game ? AT(uint64_t, game + 0x10) : 0;
    const uint64_t list = all && AT(uint32_t, all + 0x108) ? AT(uint64_t, all + 0x100) : 0;
    return list ? AT(uint64_t, list) : 0;
}
static uint32_t state(void) { return AT(uint64_t, STATE) ? AT(uint32_t, AT(uint64_t, STATE) + 4) : 0; }

// The game stands still (its time a frame is 0) and draws on: two pictures 4 s apart were the same to the last bit. Its light
// that goes round and its exposure stand still too, so only after the wait at a place, and not from one place to the next.
static void freeze(int on) {
    const uint64_t s = AT(uint64_t, STATE);
    if (s && on) ((int (*)(uint64_t, uint32_t, uint32_t))(uintptr_t)SET_STATE)(s, 4, 0);
    if (s && !on) ((int (*)(uint64_t, uint32_t))(uintptr_t)CLEAR_STATE)(s, 4);
}

// ---- pictures, in the thread that draws ----
static void* gl(const char* name) {
    static void* (*find)(const char*);
    if (!find) find = (void* (*)(const char*))dlsym(RTLD_DEFAULT, "SDL_GL_GetProcAddress");
    return find(name);
}
static void picture(void* window, const char* name) {
    void (*const get)(unsigned, int*) = (void (*)(unsigned, int*))gl("glGetIntegerv");
    void (*const store)(unsigned, int) = (void (*)(unsigned, int))gl("glPixelStorei");
    void (*const bind)(unsigned, unsigned) = (void (*)(unsigned, unsigned))gl("glBindFramebuffer"), (*const buffer)(unsigned, unsigned) = (void (*)(unsigned, unsigned))gl("glBindBuffer");
    void (*const read_pixels)(int, int, int, int, unsigned, unsigned, void*) = (void (*)(int, int, int, int, unsigned, unsigned, void*))gl("glReadPixels");
    void (*const size)(void*, int*, int*) = (void (*)(void*, int*, int*))dlsym(RTLD_DEFAULT, "SDL_GL_GetDrawableSize");
    int w = 0, h = 0, from = 0, pack = 0, align = 4;
    size(window, &w, &h);
    uint8_t* const rgb = w > 0 && h > 0 ? malloc((size_t)w * (size_t)h * 3) : NULL;
    if (!rgb) return;
    get(0x8CAA, &from), get(0x88ED, &pack), get(0x0D05, &align);
    bind(0x8CA8, 0), buffer(0x88EB, 0), store(0x0D05, 1);
    read_pixels(0, 0, w, h, 0x1907, 0x1401, rgb);
    bind(0x8CA8, (unsigned)from), buffer(0x88EB, (unsigned)pack), store(0x0D05, align);
    char path[4096];
    snprintf(path, sizeof path, "%s/%s.ppm", folder, name);
    FILE* f = fopen(path, "wb");
    if (f) {
        fprintf(f, "P6\n%d %d\n255\n", w, h);
        for (int y = h - 1; y >= 0; y--) fwrite(rgb + (size_t)y * (size_t)w * 3, 3, (size_t)w, f);
        fclose(f);
    }
    free(rgb);
    snprintf(path, sizeof path, "%s/%s.txt", folder, name);
    const uint64_t v = main_view(), who = player();
    if (v && (f = fopen(path, "w"))) {
        const float *m = (const float*)(uintptr_t)v, *e = (const float*)(uintptr_t)(v + 0xC0);
        fprintf(f, "level %s\neye %.3f %.3f %.3f\nahead %.4f %.4f %.4f\nfield up and down %.3f, across %.3f\n", (const char*)(uintptr_t)LEVEL, e[0], e[1], e[2], m[2], m[6], m[10],
                2 * atanf(1 / m[21]) * 57.29578f, 2 * atanf(1 / m[16]) * 57.29578f);
        if (who) fprintf(f, "player %.2f %.2f %.2f\n", AT(float, who + 0x70), AT(float, who + 0x74), AT(float, who + 0x78));
        fprintf(f, "tone curve %u\nstate %#x\nframe %ld\n", AT(uint32_t, TONE), state(), swaps);
        fclose(f);
    }
    say("picture %s, %d x %d", name, w, h);
}

// ---- its end ----
static volatile int ending;
static void* watch(void* unused) { // says what goes on, and if nothing draws any more leaves it alone: whoever ran it is told by the log
    (void)unused;
    int said = 0;
    for (double next = now();; usleep(200000)) {
        const double t = now();
        if (t >= next) next = t + 2, say("%ld frames, level %.60s, state %#x, view %d, player %d", swaps, (const char*)(uintptr_t)LEVEL, state(), main_view() != 0, player() != 0);
        if (ending && t - last_swap > 20 && !said) said = 1, say("STUCK: nothing drawn for 20 s and it has not ended; left as it is");
        if (!ending && t - began > number("VANILLA_DEADLINE", 120)) say("the deadline"), ending = 1;
    }
    return NULL;
}

__attribute__((visibility("default"))) void SDL_GL_SwapWindow(void* window) {
    static void (*real)(void*);
    static double there, at_pose, way;
    static int ways, frames_there, frozen;
    if (!real) real = (void (*)(void*))dlsym(RTLD_NEXT, "SDL_GL_SwapWindow");
    if (!out) { real(window); return; }
    const double t = now();
    last_swap = t;
    const double every = number("VANILLA_EVERY", 0);
    if (every > 0 && !ending && t - way > every) { char n[32]; snprintf(n, sizeof n, "way_%02d", ++ways); way = t, picture(window, n); }
    if (!ending) {
        if (!there && main_view() && player()) there = t, say("the level is there");
        if (there && now_at < 0 && t - there > number("VANILLA_SETTLE", 10)) {
            if (count) now_at = 0, at_pose = t, frames_there = 0;
            else ending = 1;
        }
        const int still = number("VANILLA_FREEZE", 1) > 0;
        if (now_at >= 0 && ++frames_there > 30 && t - at_pose > poses[now_at].wait && still && !frozen) freeze(1), frozen = 1, frames_there = 0;
        else if (now_at >= 0 && frames_there > 30 && t - at_pose > poses[now_at].wait) {
            picture(window, poses[now_at].name);
            if (frozen) freeze(0), frozen = 0;
            if (now_at + 1 < count) now_at++, at_pose = t, frames_there = 0;
            else say("all of them"), ending = 1;
        }
    }
    if (ending) { // (a closed window's event it does not heed)
        ((void (*)(void))gl("glFinish"))();
        say("the graphics card is idle: leaves");
        usleep(200000);
        _exit(0);
    }
    real(window);
    swaps++;
}

// ---- the start ----
static int is_it(struct dl_phdr_info* i, size_t size, void* found) {
    (void)size;
    if (i->dlpi_addr) return 0; // (the program itself is not moved)
    for (int k = 0; k < i->dlpi_phnum; k++) {
        if (i->dlpi_phdr[k].p_type != PT_NOTE) continue;
        const uint8_t *n = (const uint8_t*)(uintptr_t)i->dlpi_phdr[k].p_vaddr, *const end = n + i->dlpi_phdr[k].p_memsz;
        while (n + 12 <= end) {
            const uint32_t* const h = (const uint32_t*)n;
            const uint8_t* const text = n + 12 + ((h[0] + 3) & ~3u);
            if (h[2] == NT_GNU_BUILD_ID && h[1] == 20 && !memcmp(text, build, 20)) *(int*)found = 1;
            n = text + ((h[1] + 3) & ~3u);
        }
    }
    return 1;
}
static int write_code(uint64_t at, const void* bytes, size_t n) {
    void* const page = (void*)(uintptr_t)(at & ~4095ull);
    const size_t span = (at & 4095) + n > 4096 ? 8192 : 4096;
    if (mprotect(page, span, PROT_READ | PROT_WRITE | PROT_EXEC)) return 0;
    memcpy((void*)(uintptr_t)at, bytes, n);
    return !mprotect(page, span, PROT_READ | PROT_EXEC);
}
static int lead(uint64_t at, uint8_t how, uint64_t to) { // a call (E8) or jump (E9)
    uint8_t b[5] = {how};
    const int32_t by = (int32_t)(to - (at + 5));
    memcpy(b + 1, &by, 4);
    return write_code(at, b, 5);
}
__attribute__((constructor)) static void start(void) {
    char name[4096] = {0};
    int found = 0;
    if (readlink("/proc/self/exe", name, sizeof name - 1) < 0 || !strrchr(name, '/') || strcmp(strrchr(name, '/'), "/AlienIsolation")) return;
    began = last_swap = now();
    folder = getenv("VANILLA_OUT");
    if (!folder) return;
    snprintf(name, sizeof name, "%s/log.txt", folder);
    FILE* const f = fopen(name, "w");
    if (!f) return;
    dl_iterate_phdr(is_it, &found);
    if (!found) { fputs("another build of the game: nothing done\n", f), fclose(f); _exit(3); }
    static const uint8_t empty[3] = {0x31, 0xC0, 0xC3};
    const int32_t a = (int32_t)(VIEW_OUT - (VIEW_CALL + 5)), b = (int32_t)(VIEW_OUT - (VIEW_JUMP + 5));
    uint8_t* const near = mmap(NULL, 4096, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
    if (near == MAP_FAILED || memcmp((void*)(uintptr_t)OPTION, empty, 3) || AT(uint8_t, VIEW_CALL) != 0xE8 || memcmp((void*)(uintptr_t)(VIEW_CALL + 1), &a, 4) || AT(uint8_t, VIEW_JUMP) != 0xE9 ||
        memcmp((void*)(uintptr_t)(VIEW_JUMP + 1), &b, 4)) { fputs("its code is not as expected: nothing done\n", f), fclose(f); _exit(3); }
    void* const to[2] = {(void*)option, (void*)view_out};
    for (int i = 0; i < 2; i++) { near[16 * i] = 0x48, near[16 * i + 1] = 0xB8, memcpy(near + 16 * i + 2, &to[i], 8), near[16 * i + 10] = 0xFF, near[16 * i + 11] = 0xE0; } // mov rax, to; jmp rax
    const uint64_t stub = (uint64_t)(uintptr_t)near;
    if (!lead(OPTION, 0xE9, stub) || !lead(VIEW_CALL, 0xE8, stub + 16) || !lead(VIEW_JUMP, 0xE9, stub + 16)) { fputs("its code cannot be written\n", f), fclose(f); _exit(3); }
    FILE* const p = getenv("VANILLA_POSES") ? fopen(getenv("VANILLA_POSES"), "r") : NULL;
    char line[256];
    while (p && count < 256 && fgets(line, sizeof line, p)) {
        Pose* const q = &poses[count];
        q->wait = 2;
        if (line[0] != '#' && sscanf(line, "%63s %f %f %f %f %f %f", q->name, &q->at[0], &q->at[1], &q->at[2], &q->heading, &q->pitch, &q->wait) >= 6) count++;
    }
    if (p) fclose(p);
    field = (float)number("VANILLA_FOV", 69.9);
    out = f;
    say("%d places, %.1f degrees", count, (double)field);
    pthread_t t;
    pthread_create(&t, NULL, watch, NULL);
}
