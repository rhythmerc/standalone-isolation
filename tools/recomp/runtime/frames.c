// frames.so, preloaded into the game, the original or the lifted: what a frame costs, by thread, and pictures of it.
// ISO_FRAMES=<folder>: frames.txt there gets a line a second (time, frames, the CPU milliseconds a frame of every thread that did
// something), and shot_NNN.ppm a picture every ISO_SHOTS seconds (0: none).
// ISO_PROFILE=<from>,<to>: where the processor was between those seconds, a sample each 2 ms of CPU time: profile.txt (thread,
// file, place in it), which tools/recomp/profile.py adds up.
#define _GNU_SOURCE
#include <dirent.h>
#include <dlfcn.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <ucontext.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

enum { MOST = 512 };
typedef struct { int id; uint64_t ns; char name[20]; } Thread;
static Thread before[MOST];
static int befores;
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }

static int look(Thread* to) {
    DIR* d = opendir("/proc/self/task");
    int n = 0;
    for (struct dirent* e; d && (e = readdir(d)) && n < MOST;) {
        if (e->d_name[0] == '.') continue;
        char path[300];
        Thread t = {atoi(e->d_name), 0, ""};
        unsigned long long ns = 0;
        snprintf(path, sizeof path, "/proc/self/task/%s/schedstat", e->d_name);
        FILE* f = fopen(path, "r");
        if (f) { if (fscanf(f, "%llu", &ns) == 1) t.ns = ns; fclose(f); }
        snprintf(path, sizeof path, "/proc/self/task/%s/comm", e->d_name);
        if ((f = fopen(path, "r"))) { if (fscanf(f, "%19[^\n]", t.name) != 1) t.name[0] = 0; fclose(f); }
        for (char* p = t.name; *p; p++) if (*p == ' ') *p = '_';
        to[n++] = t;
    }
    if (d) closedir(d);
    return n;
}

enum { SAMPLES = 1 << 18 };
static struct { uint64_t at; int thread; } samples[SAMPLES];
static unsigned taken;
static void on_time(int s, siginfo_t* i, void* context) {
    (void)s, (void)i;
    const unsigned n = __atomic_fetch_add(&taken, 1, __ATOMIC_RELAXED);
    if (n < SAMPLES) samples[n].thread = (int)syscall(SYS_gettid), samples[n].at = (uint64_t)((ucontext_t*)context)->uc_mcontext.gregs[REG_RIP];
}
static void profile(const char* folder, int on) {
    if (on) {
        struct sigaction a = {0};
        a.sa_sigaction = on_time, a.sa_flags = SA_SIGINFO | SA_RESTART;
        sigaction(SIGPROF, &a, NULL);
    }
    const struct itimerval t = on ? (struct itimerval){{0, 2000}, {0, 2000}} : (struct itimerval){{0, 0}, {0, 0}};
    setitimer(ITIMER_PROF, &t, NULL);
    if (on) return;
    char path[4096];
    snprintf(path, sizeof path, "%s/profile.txt", folder);
    FILE* f = fopen(path, "w");
    static Thread names[MOST];
    const int n = look(names);
    for (unsigned i = 0; f && i < taken && i < SAMPLES; i++) {
        const char* name = "?";
        for (int j = 0; j < n; j++) if (names[j].id == samples[i].thread) name = names[j].name;
        Dl_info d = {0};
        dladdr((void*)(uintptr_t)samples[i].at, &d);
        fprintf(f, "%s:%d %#lx %s\n", name, samples[i].thread, (long)(samples[i].at - (d.dli_fbase && (uint64_t)(uintptr_t)d.dli_fbase != 0x400000 ? (uint64_t)(uintptr_t)d.dli_fbase : 0)), d.dli_fname ? d.dli_fname : "?");
    }
    if (f) fclose(f);
}

static void picture(const char* folder, int number) {
    void* (*const find)(const char*) = (void* (*)(const char*))dlsym(RTLD_DEFAULT, "SDL_GL_GetProcAddress");
    void (*const viewport)(unsigned, int*) = (void (*)(unsigned, int*))find("glGetIntegerv");
    void (*const store)(unsigned, int) = (void (*)(unsigned, int))find("glPixelStorei"), (*const bind)(unsigned, unsigned) = (void (*)(unsigned, unsigned))find("glBindFramebuffer");
    void (*const buffer)(unsigned, unsigned) = (void (*)(unsigned, unsigned))find("glBindBuffer");
    void (*const read_pixels)(int, int, int, int, unsigned, unsigned, void*) = (void (*)(int, int, int, int, unsigned, unsigned, void*))find("glReadPixels");
    int read_from = 0, pack = 0, align = 4;
    enum { W = 1280, H = 720 };
    uint8_t* const rgb = malloc(W * H * 3);
    if (!rgb) return;
    viewport(0x8CAA, &read_from), viewport(0x88ED, &pack), viewport(0x0D05, &align);
    bind(0x8CA8, 0), buffer(0x88EB, 0), store(0x0D05, 1);
    read_pixels(0, 0, W, H, 0x1907, 0x1401, rgb);
    bind(0x8CA8, (unsigned)read_from), buffer(0x88EB, (unsigned)pack), store(0x0D05, align);
    char path[4096];
    snprintf(path, sizeof path, "%s/shot_%03d.ppm", folder, number);
    FILE* f = fopen(path, "wb");
    if (f) {
        fprintf(f, "P6\n%d %d\n255\n", W, H);
        for (int y = H - 1; y >= 0; y--) fwrite(rgb + y * W * 3, 3, W, f);
        fclose(f);
    }
    free(rgb);
}

__attribute__((visibility("default"))) void SDL_GL_SwapWindow(void* window) {
    static void (*real)(void*);
    static FILE* out;
    static const char* folder;
    static double began, last, shot_at, every;
    static int frames, shots;
    if (!real) {
        real = (void (*)(void*))dlsym(RTLD_NEXT, "SDL_GL_SwapWindow");
        folder = getenv("ISO_FRAMES");
        every = getenv("ISO_SHOTS") ? atof(getenv("ISO_SHOTS")) : 0;
        char path[4096];
        snprintf(path, sizeof path, "%s/frames.txt", folder ? folder : ".");
        out = folder ? fopen(path, "w") : NULL;
        began = last = shot_at = now();
        befores = look(before);
    }
    if (out && every > 0 && now() - shot_at >= every) shot_at = now(), picture(folder, ++shots);
    real(window);
    frames++;
    const double t = now();
    static int profiling;
    static double from = -1, to = -1;
    if (from < 0) { const char* p = getenv("ISO_PROFILE"); if (!p || sscanf(p, "%lf,%lf", &from, &to) != 2) from = to = 1e18; }
    if (profiling == 0 && t - began >= from) profiling = 1, profile(folder, 1);
    if (profiling == 1 && t - began >= to) profiling = 2, profile(folder, 0);
    if (!out || t - last < 1) return;
    static Thread after[MOST];
    const int n = look(after);
    fprintf(out, "%.1f %d %.2f", t - began, frames, (t - last) * 1e3 / frames);
    for (int i = 0; i < n; i++) {
        uint64_t was = 0;
        for (int j = 0; j < befores; j++) if (before[j].id == after[i].id) was = before[j].ns;
        const double ms = (double)(after[i].ns - was) / 1e6 / frames;
        if (ms >= 0.02) fprintf(out, " %s:%d=%.2f", after[i].name, after[i].id, ms);
    }
    fputc('\n', out), fflush(out);
    memcpy(before, after, sizeof before), befores = n, last = t, frames = 0;
}
