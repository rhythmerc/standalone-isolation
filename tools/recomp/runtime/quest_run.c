// quest_run <folder with lifted.so, its libraries' and libgnustl_shared.so> <the player's folder: bin, lib/x86_64> [arguments]: starts the game's lifted code on Android.
// What the binary imports is found here, then in the C++ library it was built with (GCC's, as the NDK had it until r17), then in
// Android's own. Here is only what differs between glibc on x86-64 and Android's C library on ARM: layouts, numbers, checked forms.
//
//
// Built with ISO_LIBRARY it is libgame.so instead, for an app that hosts the game (src/viewer/game_host.h).
//
//   ISO_GO_ON=1    an import that is missing gives 0, and is named once
//   ISO_EXIT=1     where it ends itself, says from where
//   ISO_FILES=1    names each file it opens
//   ISO_CPUS=8     says there are so many processors
//   ISO_SCENE=f    writes the scene of each frame to a file (docs/SCENE.md)
//   ISO_REACH=1    what a hand touches can be used from anywhere, for tests
//   ISO_INIT=1     only the constructors of the game's globals
#define _GNU_SOURCE
#include "nothing_film.h"
#include "quest.h"
#include "scene.h"
#include "steps.h"
#include "film_decoder.h"
#include "own_view.h"
#include "carried.h"
#include "jump.h"
#include "sounds.h"
#include "terminal.h"
#include "ladder.h"
#include "patient.h"
#include "frame_times.h"
#include <ctype.h>
#include <dlfcn.h>
#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <link.h>
#include <locale.h>
#include <malloc.h>
#include <math.h>
#include <pthread.h>
#include <regex.h>
#include <sched.h>
#include <semaphore.h>
#include <signal.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#include <wchar.h>
#define SAY(...) dprintf(2, "lifted: " __VA_ARGS__)
static __typeof__(guest_call)* call;
static __typeof__(guest_tid)* tid;
static void *cxx, *others[2];

// ---- lists of arguments: x86-64's, as ARM's over the same memory ----
typedef struct { uint32_t gp, fp; uint8_t *stacked, *saved; } GuestList;
static va_list* arguments(va_list* to, const GuestList* g) {
    struct { void *stack, *gr_top, *vr_top; int gr_offs, vr_offs; } a = {g->stacked, g->saved + 48, g->saved + 176, (int)g->gp - 48, (int)g->fp - 176};
    _Static_assert(sizeof a == sizeof(va_list), "ARM64's va_list");
    memcpy(to, &a, sizeof a);
    return to;
}
#define LIST va_list l; arguments(&l, g)
static int my_vsnprintf(char* to, size_t n, const char* f, const GuestList* g) { LIST; return vsnprintf(to, n, f, l); }
static int my_vsnprintf_chk(char* to, size_t n, int flag, size_t room, const char* f, const GuestList* g) { (void)flag, (void)room; LIST; return vsnprintf(to, n, f, l); }
static int my_vsprintf(char* to, const char* f, const GuestList* g) { LIST; return vsprintf(to, f, l); }
static int my_vsprintf_chk(char* to, int flag, size_t room, const char* f, const GuestList* g) { (void)flag, (void)room; LIST; return vsprintf(to, f, l); }
static int my_vfprintf_chk(FILE* to, int flag, const char* f, const GuestList* g) { (void)flag; LIST; return vfprintf(to, f, l); }
static int my_vfscanf(FILE* from, const char* f, const GuestList* g) { LIST; return vfscanf(from, f, l); }
static int my_vsscanf(const char* from, const char* f, const GuestList* g) { LIST; return vsscanf(from, f, l); }
static int my_vswscanf(const wchar_t* from, const wchar_t* f, const GuestList* g) { LIST; return vswscanf(from, f, l); }
#define GIVEN(last, expression) va_list l; va_start(l, last); const int r = expression; va_end(l); return r
static int my_snprintf_chk(char* to, size_t n, int flag, size_t room, const char* f, ...) { (void)flag, (void)room; GIVEN(f, vsnprintf(to, n, f, l)); }
static int my_sprintf_chk(char* to, int flag, size_t room, const char* f, ...) { (void)flag, (void)room; GIVEN(f, vsprintf(to, f, l)); }
static int my_fprintf_chk(FILE* to, int flag, const char* f, ...) { (void)flag; GIVEN(f, vfprintf(to, f, l)); }
static int my_printf_chk(int flag, const char* f, ...) { (void)flag; GIVEN(f, vprintf(f, l)); }
static int my_dprintf_chk(int to, int flag, const char* f, ...) { (void)flag; GIVEN(f, vdprintf(to, f, l)); }

// ---- the checked forms ----
static void* my_memcpy_chk(void* to, const void* from, size_t n, size_t room) { (void)room; return memcpy(to, from, n); }
static void* my_memset_chk(void* to, int v, size_t n, size_t room) { (void)room; return memset(to, v, n); }
static char* my_strcpy_chk(char* to, const char* from, size_t room) { (void)room; return strcpy(to, from); }
static char* my_stpcpy_chk(char* to, const char* from, size_t room) { (void)room; return stpcpy(to, from); }
static char* my_strcat_chk(char* to, const char* from, size_t room) { (void)room; return strcat(to, from); }
static char* my_strncpy_chk(char* to, const char* from, size_t n, size_t room) { (void)room; return strncpy(to, from, n); }
static char* my_strncat_chk(char* to, const char* from, size_t n, size_t room) { (void)room; return strncat(to, from, n); }
static long my_fdelt_chk(long d) { return d / 64; }
static void my_assert_fail(const char* what, const char* file, unsigned line, const char* function) { SAY("assert: %s, %s:%u, %s\n", what, file, line, function); abort(); }

// ---- files ----
typedef struct { uint64_t dev, ino, nlink; uint32_t mode, uid, gid, pad; uint64_t rdev; int64_t size, blksize, blocks; struct timespec at, mt, ct; int64_t unused[3]; } GuestStat;
_Static_assert(sizeof(GuestStat) == 144, "x86-64's struct stat");
static int filled(int r, const struct stat* s, GuestStat* to) {
    if (r) return r;
    *to = (GuestStat){.dev = s->st_dev, .ino = s->st_ino, .nlink = s->st_nlink, .mode = s->st_mode, .uid = s->st_uid, .gid = s->st_gid, .rdev = s->st_rdev,
                      .size = s->st_size, .blksize = s->st_blksize, .blocks = s->st_blocks, .at = s->st_atim, .mt = s->st_mtim, .ct = s->st_ctim};
    return 0;
}
static int my_xstat(int version, const char* path, GuestStat* to) { (void)version; struct stat s; return filled(stat(path, &s), &s, to); }
static int my_lxstat(int version, const char* path, GuestStat* to) { (void)version; struct stat s; return filled(lstat(path, &s), &s, to); }
static int my_fxstat(int version, int fd, GuestStat* to) { (void)version; struct stat s; return filled(fstat(fd, &s), &s, to); }
static int flags(int v) { // these four have other numbers on ARM
    const int is = v & ~(0x4000 | 0x8000 | 0x10000 | 0x20000);
    return is | (v & 0x4000 ? O_DIRECT : 0) | (v & 0x10000 ? O_DIRECTORY : 0) | (v & 0x20000 ? O_NOFOLLOW : 0);
}
static int files_named;
static void (*player_opened)(const char*);
// ISO_ONLY: not all of its levels are there (tools/setup). As it goes on to one that is not, it ends.
static char folder[400], game[400];
static void level_there(void) {
    static int only = -1;
    static char was[128];
    if (only < 0) only = getenv("ISO_ONLY") != NULL;
    const char* const level = (const char*)(uintptr_t)0x402CCE0; // (docs/SCENE.md)
    if (!only || !*level || !strncmp(was, level, sizeof was - 1)) return;
    snprintf(was, sizeof was, "%s", level);
    char path[600];
    const size_t start = (size_t)snprintf(path, sizeof path, "%s/share/data/", game);
    snprintf(path + start, sizeof path - start, "%s", was);
    for (char* c = path + start; *c; c++) *c = *c == '\\' ? '/' : (char)tolower(*c);
    if (access(path, F_OK)) SAY("%s is not here: the end\n", was), _exit(0);
}
static void name_file(const char* path) { level_there(); if (player_opened) player_opened(path); if (files_named) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); SAY("%ld.%ld opens %s\n", (long)t.tv_sec % 10000, t.tv_nsec / 100000000, path); } }
// The companies' films at the start, which the game has no way past: once a button is pressed in one, the picture it is at becomes its
// last, and the game goes on as it does after that. (Its own scenes have a way: A, held.)
static unsigned (*player_presses)(void);
static void (*player_wheel)(int); // the game's wheel is up
static uint64_t (*first_given)(void);
static FILE* logo_file;
static unsigned logo_presses;
// A level's script, as the game reads it: it has the file open twice at a time, and reads from the first.
static FILE* script_files[4];
static int script_file(FILE* f, FILE* now) { for (int i = 0; f && i < 4; i++) if (script_files[i] == f) { script_files[i] = now; return 1; } return 0; }
static void script_opened(FILE* f) { for (int i = 0; i < 4; i++) if (!script_files[i]) { script_files[i] = f; return; } }
static FILE* my_fopen(const char* path, const char* how) {
    name_file(path);
    const char* const name = strrchr(path, '/') ? strrchr(path, '/') + 1 : path;
    // The first film, 15 s of a wheel that turns over a green picture, loads nothing: the loading comes after the companies' films, behind a
    // screen of its own. So a film of nothing takes its place. (Not to be had: it is skipped by a button like the others.)
    FILE* const none = !strcasecmp(name, "loading_ident.webm") ? film_of_nothing() : NULL;
    if (none) return none;
    FILE* const f = fopen(path, how);
    if (f && !strcasecmp(name, "commands.bin")) script_opened(f);
    if (f && player_presses && (!strcasecmp(name, "loading_ident.webm") || !strcasecmp(name, "fox_ident.webm") || !strcasecmp(name, "ca_feral_ident.webm"))) logo_presses = player_presses(), logo_file = f;
    return f;
}
static int my_fclose(FILE* f) { if (f && f == logo_file) logo_file = NULL; script_file(f, NULL); return fclose(f); }
static size_t my_fread(void* to, size_t one, size_t many, FILE* f) {
    const size_t n = fread(to, one, many, f);
    if (n * one > 100000 && script_file(f, f)) { // (its commands, then its data, each in one piece; the links are in the data)
        const int links = terminal_script(to, n * one);
        if (links) SAY("the terminals' script: %d links changed\n", links);
    }
    return n;
}
// Before 0x1917e90, which gets a film's next picture for Flash, or finds that the last was it: from what it is given (+0x38, +8, +0x7c0)
// to the film, with how many pictures (+8), the one it is at (+0xc) and its player (+0x630), whose reader (+0x88) has the file (+8).
static void film_step(void) {
    if (!logo_file || player_presses() == logo_presses) return;
    const uint64_t flash = *(const uint64_t*)(first_given() + 0x38), held = flash ? *(const uint64_t*)(flash + 8) : 0;
    const uint64_t at = held ? *(const uint64_t*)(held + 0x7c0) : 0, film = at ? *(const uint64_t*)at : 0, player = film ? *(const uint64_t*)(film + 0x630) : 0;
    const uint64_t reader = player ? *(const uint64_t*)(player + 0x88) : 0;
    if (reader && *(FILE* const*)(reader + 8) == logo_file) *(uint32_t*)(film + 8) = *(const uint32_t*)(film + 0xc), logo_file = NULL;
}
static int my_open(const char* path, int how, unsigned mode) { name_file(path); return open(path, flags(how), mode); }
static int my_open_2(const char* path, int how) { return open(path, flags(how), 0); }

// ---- numbers that name something ----
static long my_sysconf(int what) {
    if ((what == 83 || what == 84) && getenv("ISO_CPUS")) return atoi(getenv("ISO_CPUS"));
    switch (what) {
    case 2: return sysconf(_SC_CLK_TCK);
    case 4: return sysconf(_SC_OPEN_MAX);
    case 30: return sysconf(_SC_PAGESIZE);
    case 83: return sysconf(_SC_NPROCESSORS_CONF);
    case 84: return sysconf(_SC_NPROCESSORS_ONLN);
    case 85: return sysconf(_SC_PHYS_PAGES);
    case 86: return sysconf(_SC_AVPHYS_PAGES);
    }
    SAY("sysconf(%d) is not known here\n", what);
    errno = EINVAL;
    return -1;
}
static long my_syscall(long which, long a, long b, long c, long d, long e, long f) { // x86-64's numbers
    switch (which) {
    case 39: return getpid();
    case 186: return tid();
    case 202: return syscall(SYS_futex, a, b, c, d, e, f);
    case 234: return syscall(SYS_tgkill, a, b, c);
    }
    SAY("system call %ld is not known here\n", which);
    errno = ENOSYS;
    return -1;
}
static size_t my_confstr(int what, char* to, size_t room) { (void)what; if (room) *to = 0; return 0; }

// ---- threads: Android's attributes for a mutex and a condition are 8 bytes, glibc's 4 ----
static int my_mutexattr_init(int* a) { *a = PTHREAD_MUTEX_NORMAL; return 0; }
static int my_mutexattr_settype(int* a, int type) { *a = type; return 0; } // (the same numbers)
static int my_attr_none(void* a) { (void)a; return 0; }
static int my_condattr_init(int* a) { *a = 0; return 0; }
static int my_mutex_init(pthread_mutex_t* m, const int* type) {
    pthread_mutexattr_t a;
    pthread_mutexattr_init(&a);
    if (type) pthread_mutexattr_settype(&a, *type);
    return pthread_mutex_init(m, &a);
}
static int my_cond_init(pthread_cond_t* c, const int* a) { (void)a; return pthread_cond_init(c, NULL); }
// Every library's threads too: one may come to run the game's code, and lifted code needs more stack than Android's 1 MB.
SHARED int pthread_create(pthread_t* to, const pthread_attr_t* how, void* (*function)(void*), void* with) {
    static int (*real)(pthread_t*, const pthread_attr_t*, void* (*)(void*), void*);
    if (!real) real = (__typeof__(real))dlsym(RTLD_NEXT, "pthread_create");
    pthread_attr_t a;
    int state = PTHREAD_CREATE_JOINABLE;
    if (how) pthread_attr_getdetachstate(how, &state);
    pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, state);
    pthread_attr_setstacksize(&a, 16 << 20);
    const int r = real(to, &a, function, with);
    pthread_attr_destroy(&a);
    return r;
}
// One made by glibc's initialiser has its type at 16, where Android's keeps nothing; Android's has it in its first two bytes.
static inline pthread_mutex_t* typed(pthread_mutex_t* m) {
    const int type = ((const int*)m)[4];
    uint16_t was = 0;
    if (__builtin_expect(type == 1 || type == 2, 0)) __atomic_compare_exchange_n((uint16_t*)m, &was, (uint16_t)(type << 14), 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED);
    return m;
}
static int my_mutex_lock(pthread_mutex_t* m) { return pthread_mutex_lock(typed(m)); }
static int my_mutex_trylock(pthread_mutex_t* m) { return pthread_mutex_trylock(typed(m)); }

// ---- reads and writes in the background: Android has none; one thread does them in order ----
typedef struct Aio { int fd, op, priority, pad; void* at; size_t size; uint64_t value; int signal, notify; uint64_t function, attributes, unused[4]; struct Aio* next; int absolute, policy, error, pad2; ssize_t result; int64_t offset; } Aio;
_Static_assert(offsetof(Aio, error) == 112 && offsetof(Aio, result) == 120 && offsetof(Aio, offset) == 128, "glibc's struct aiocb");
static Aio *aio_first, **aio_last = &aio_first;
static pthread_mutex_t aio_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t aio_some = PTHREAD_COND_INITIALIZER, aio_done = PTHREAD_COND_INITIALIZER;
static void* aio_worker(void* none) {
    pthread_mutex_lock(&aio_lock);
    for (;;) {
        while (!aio_first) pthread_cond_wait(&aio_some, &aio_lock);
        Aio* const a = aio_first;
        if (!(aio_first = a->next)) aio_last = &aio_first;
        pthread_mutex_unlock(&aio_lock);
        const ssize_t n = a->op ? pwrite(a->fd, a->at, a->size, a->offset) : pread(a->fd, a->at, a->size, a->offset);
        const int error = n < 0 ? errno : 0, notify = a->notify; // (once it is told, the game may free it)
        const uint64_t function = a->function, value = a->value;
        pthread_mutex_lock(&aio_lock);
        a->result = n;
        __atomic_store_n(&a->error, error, __ATOMIC_RELEASE);
        pthread_cond_broadcast(&aio_done);
        if (notify == SIGEV_THREAD) { pthread_mutex_unlock(&aio_lock); call(function, value, 0, 0); pthread_mutex_lock(&aio_lock); }
        else if (notify == SIGEV_SIGNAL) SAY("a signal for a finished read is not given\n");
    }
    return none;
}
static int aio_give(Aio* a, int op) {
    static int started;
    pthread_t t;
    a->op = op, a->next = NULL, a->error = EINPROGRESS;
    pthread_mutex_lock(&aio_lock);
    *aio_last = a, aio_last = &a->next;
    if (!started) started = !pthread_create(&t, NULL, aio_worker, NULL);
    pthread_cond_signal(&aio_some);
    pthread_mutex_unlock(&aio_lock);
    return 0;
}
static int my_aio_read(Aio* a) { return aio_give(a, 0); }
static int my_aio_write(Aio* a) { return aio_give(a, 1); }
static int my_aio_error(const Aio* a) { return __atomic_load_n(&a->error, __ATOMIC_ACQUIRE); }
static ssize_t my_aio_return(Aio* a) { return a->result; }
static int my_aio_suspend(const Aio* const* all, int count, const struct timespec* most) {
    struct timespec until;
    clock_gettime(CLOCK_REALTIME, &until);
    if (most) until.tv_sec += most->tv_sec, until.tv_nsec += most->tv_nsec;
    if (until.tv_nsec >= 1000000000) until.tv_nsec -= 1000000000, until.tv_sec++;
    int r = 0;
    pthread_mutex_lock(&aio_lock);
    for (;;) {
        int any = 0;
        for (int i = 0; i < count; i++) any |= all[i] && all[i]->error != EINPROGRESS;
        if (any) break;
        if (most ? pthread_cond_timedwait(&aio_done, &aio_lock, &until) : pthread_cond_wait(&aio_done, &aio_lock)) { errno = EAGAIN, r = -1; break; }
    }
    pthread_mutex_unlock(&aio_lock);
    return r;
}

// ---- patterns: glibc's regex_t is 64 bytes, its places 4 each; ours is kept where its buffer was ----
typedef struct { regex_t* ours; uint64_t unused[5]; size_t groups; uint64_t more; } GuestRegex;
_Static_assert(sizeof(GuestRegex) == 64 && offsetof(GuestRegex, groups) == 48, "glibc's regex_t");
static int my_regcomp(GuestRegex* to, const char* pattern, int how) {
    memset(to, 0, sizeof *to);
    to->ours = malloc(sizeof *to->ours);
    const int r = regcomp(to->ours, pattern, (how & 3) | (how & 4 ? REG_NEWLINE : 0) | (how & 8 ? REG_NOSUB : 0));
    if (r) free(to->ours), to->ours = NULL;
    else to->groups = to->ours->re_nsub;
    return r;
}
static int my_regexec(const GuestRegex* in, const char* text, size_t n, int32_t (*to)[2], int how) {
    regmatch_t found[32];
    const size_t have = n < 32 ? n : 32;
    const int r = regexec(in->ours, text, have, found, how & 3);
    for (size_t i = 0; !r && to && i < n; i++) to[i][0] = i < have ? (int32_t)found[i].rm_so : -1, to[i][1] = i < have ? (int32_t)found[i].rm_eo : -1;
    return r;
}
static void my_regfree(GuestRegex* r) { if (r->ours) regfree(r->ours), free(r->ours); r->ours = NULL; }
static int my_getaddrinfo(void) { return -2; } // no such name: it is offline
typedef struct { uint64_t to, with; } Start;
static void* thread(void* given) { const Start s = *(Start*)given; free(given); return (void*)(uintptr_t)call(s.to, s.with, 0, 0); }
static int my_thread(pthread_t* to, const pthread_attr_t* how, uint64_t function, uint64_t with) {
    Start* const s = malloc(sizeof *s);
    *s = (Start){function, with};
    const int r = pthread_create(to, how, thread, s);
    if (r) free(s);
    return r;
}
static uint64_t (*thread_at)(void);
static uint64_t my_tls(const uint64_t* index) { return thread_at() - 0x710 + index[1]; }
static void my_once_proxy(void) { call(*(uint64_t*)(uintptr_t)(my_tls((uint64_t[2]){0}) - 16), 0, 0, 0); } // (std::__once_call: quest.c puts it there)

// ---- letters: glibc's tables ----
static uint16_t kinds[384];
static int32_t lower[384], upper[384];
static const uint16_t *kinds_at = kinds + 128;
static const int32_t *lower_at = lower + 128, *upper_at = upper + 128;
static const uint16_t** my_ctype_b(void) { return &kinds_at; }
static const int32_t** my_ctype_lower(void) { return &lower_at; }
static const int32_t** my_ctype_upper(void) { return &upper_at; }
static void letters(void) {
    for (int c = -128; c < 256; c++) {
        lower[c + 128] = c >= 0 && c < 128 ? tolower(c) : c, upper[c + 128] = c >= 0 && c < 128 ? toupper(c) : c;
        if (c < 0 || c > 127) continue;
        kinds[c + 128] = (uint16_t)((isupper(c) ? 1 << 8 : 0) | (islower(c) ? 1 << 9 : 0) | (isalpha(c) ? 1 << 10 : 0) | (isdigit(c) ? 1 << 11 : 0) | (isxdigit(c) ? 1 << 12 : 0)
            | (isspace(c) ? 1 << 13 : 0) | (isprint(c) ? 1 << 14 : 0) | (isgraph(c) ? 1 << 15 : 0) | (isblank(c) ? 1 : 0) | (iscntrl(c) ? 2 : 0) | (ispunct(c) ? 4 : 0) | (isalnum(c) ? 8 : 0));
    }
}

static int nothing(void) { return 0; }
static void my_uuid(uint8_t* to) { arc4random_buf(to, 16); to[6] = (uint8_t)((to[6] & 15) | 64), to[8] = (uint8_t)((to[8] & 63) | 128); }
static void* my_rawmemchr(const void* from, int c) { return memchr(from, c, SIZE_MAX / 2); }
static int my_ftime(struct { time_t t; uint16_t ms; int16_t zone, dst; }* to) { struct timespec n; clock_gettime(CLOCK_REALTIME, &n); to->t = n.tv_sec, to->ms = (uint16_t)(n.tv_nsec / 1000000), to->zone = to->dst = 0; return 0; }
static char* my_gcvt(double v, int digits, char* to) { sprintf(to, "%.*g", digits, v); return to; }
static int my_popcount(uint64_t v) { return __builtin_popcountll(v); }
static void* my_dlopen(const char* name, int how) { // Steam's: the stand-in for it (tools/steam/standin.c)
    char path[512];
    snprintf(path, sizeof path, "%s/libsteam_api.so", folder);
    void* const found = name && strstr(name, "libsteam_api.so") ? dlopen(path, how & 3 ? how & 3 : RTLD_NOW) : NULL;
    SAY("dlopen %s: %s\n", name ? name : "itself", found ? "here" : "no");
    return found;
}
// The program is the game's, whoever asks.
static ssize_t my_readlink(const char* path, char* to, size_t room) {
    if (strcmp(path, "/proc/self/exe")) return readlink(path, to, room);
    char is[512];
    const size_t n = (size_t)snprintf(is, sizeof is, "%s/bin/AlienIsolation", game);
    memcpy(to, is, n < room ? n : room);
    return (ssize_t)(n < room ? n : room);
}
static char* my_realpath(const char* path, char* to) {
    if (strcmp(path, "/proc/self/exe")) return realpath(path, to);
    if (!to) to = malloc(4096);
    to[my_readlink(path, to, 4095)] = 0;
    return to;
}
static void my_exit(int code) { SAY("exit(%d)\n", code); if (getenv("ISO_EXIT")) abort(); _exit(code); }

static const struct { const char* name; void* here; } ours[] = {
#define F(name, here) {name, (void*)(here)}
    F("vsnprintf", my_vsnprintf), F("__vsnprintf_chk", my_vsnprintf_chk), F("vsprintf", my_vsprintf), F("__vsprintf_chk", my_vsprintf_chk), F("__vfprintf_chk", my_vfprintf_chk),
    F("vfscanf", my_vfscanf), F("vsscanf", my_vsscanf), F("vswscanf", my_vswscanf), F("__snprintf_chk", my_snprintf_chk), F("__sprintf_chk", my_sprintf_chk),
    F("__fprintf_chk", my_fprintf_chk), F("__printf_chk", my_printf_chk), F("__dprintf_chk", my_dprintf_chk), F("__memcpy_chk", my_memcpy_chk), F("__memset_chk", my_memset_chk),
    F("__strcpy_chk", my_strcpy_chk), F("__stpcpy_chk", my_stpcpy_chk), F("__strcat_chk", my_strcat_chk), F("__strncpy_chk", my_strncpy_chk), F("__strncat_chk", my_strncat_chk),
    F("__fdelt_chk", my_fdelt_chk), F("__assert_fail", my_assert_fail), F("__atan2f_finite", atan2f), F("__powf_finite", powf),
    F("__xstat", my_xstat), F("__xstat64", my_xstat), F("__lxstat64", my_lxstat), F("__fxstat64", my_fxstat), F("fopen", my_fopen), F("fopen64", my_fopen), F("open", my_open), F("open64", my_open), F("fclose", my_fclose), F("fread", my_fread), F("__open64_2", my_open_2),
    F("sysconf", my_sysconf), F("syscall", my_syscall), F("confstr", my_confstr), F("__errno_location", __errno), F("ftime", my_ftime), F("gcvt", my_gcvt), F("__popcountdi2", my_popcount),
    F("pthread_mutexattr_init", my_mutexattr_init), F("pthread_mutexattr_settype", my_mutexattr_settype), F("pthread_mutexattr_destroy", my_attr_none),
    F("pthread_condattr_init", my_condattr_init), F("pthread_condattr_destroy", my_attr_none), F("pthread_mutex_init", my_mutex_init), F("pthread_cond_init", my_cond_init),
    F("sem_trywait", patient_trywait), F("pthread_mutex_lock", my_mutex_lock), F("pthread_mutex_trylock", my_mutex_trylock),
    F("aio_read64", my_aio_read), F("aio_write64", my_aio_write), F("aio_error64", my_aio_error), F("aio_return64", my_aio_return), F("aio_suspend64", my_aio_suspend),
    F("regcomp", my_regcomp), F("regexec", my_regexec), F("regfree", my_regfree), F("getaddrinfo", my_getaddrinfo),
    F("pthread_create", my_thread), F("__pthread_key_create", pthread_key_create), F("__tls_get_addr", my_tls), F("__once_proxy", my_once_proxy),
    F("__ctype_b_loc", my_ctype_b), F("__ctype_tolower_loc", my_ctype_lower), F("__ctype_toupper_loc", my_ctype_upper), F("dlopen", my_dlopen), F("readlink", my_readlink), F("realpath", my_realpath), F("exit", my_exit), F("_exit", my_exit), F("_Exit", my_exit),
    F("uuid_generate_random", my_uuid), F("uuid_generate_time", my_uuid), F("__rawmemchr", my_rawmemchr), F("__fxstat", my_fxstat),
    F("__timezone", &timezone), F("__tzname", tzname), F("sigaction", nothing), F("signal", nothing), // (its handler for faults would take ours away)
};

// Each side has its own copy of the C++ library's data the game copies (the empty string that is never freed, for one): theirs is
// made the game's, through the library's table of addresses, as the PC's loader does.
static void one_copy(uint64_t theirs, uint64_t games, uint64_t bytes) {
    Dl_info d;
    if (!dladdr((void*)(uintptr_t)theirs, &d)) return;
    const uint64_t base = (uint64_t)(uintptr_t)d.dli_fbase;
    const Elf64_Ehdr* const head = (const Elf64_Ehdr*)d.dli_fbase;
    const Elf64_Phdr* const parts = (const Elf64_Phdr*)(uintptr_t)(base + head->e_phoff);
    const Elf64_Dyn* dynamic = NULL;
    for (int i = 0; i < head->e_phnum; i++) if (parts[i].p_type == PT_DYNAMIC) dynamic = (const Elf64_Dyn*)(uintptr_t)(base + parts[i].p_vaddr);
    const Elf64_Rela* r = NULL;
    uint64_t size = 0;
    for (; dynamic && dynamic->d_tag; dynamic++) {
        if (dynamic->d_tag == DT_RELA) r = (const Elf64_Rela*)(uintptr_t)(base + dynamic->d_un.d_ptr);
        if (dynamic->d_tag == DT_RELASZ) size = dynamic->d_un.d_val;
    }
    for (uint64_t i = 0; i < size / sizeof *r; i++) {
        if (ELF64_R_TYPE(r[i].r_info) != R_AARCH64_RELATIVE || base + (uint64_t)r[i].r_addend - theirs >= bytes) continue;
        uint64_t* const at = (uint64_t*)(uintptr_t)(base + r[i].r_offset);
        mprotect((void*)((uintptr_t)at & ~4095ull), 8192, PROT_READ | PROT_WRITE);
        *at = games + (base + (uint64_t)r[i].r_addend - theirs);
    }
}

static uint64_t resolve(const char* name, uint64_t data, uint64_t bytes) {
    for (unsigned i = 0; i < sizeof ours / sizeof *ours; i++) if (!strcmp(ours[i].name, name)) return (uint64_t)(uintptr_t)ours[i].here;
    if (!strcmp(name, "longjmp") || !strcmp(name, "__longjmp_chk")) return (uint64_t)(uintptr_t)dlsym(RTLD_DEFAULT, "guest_longjmp");
    static FILE* standard[3];
    standard[0] = stdin, standard[1] = stdout, standard[2] = stderr;
    if (data && !strcmp(name, "stdin")) return (uint64_t)(uintptr_t)&standard[0];
    if (data && !strcmp(name, "stdout")) return (uint64_t)(uintptr_t)&standard[1];
    if (data && !strcmp(name, "stderr")) return (uint64_t)(uintptr_t)&standard[2];
    void* at = dlsym(cxx, name); // (its own and, after it, what it needs: Android's libc and libm)
    for (int i = 0; i < 2 && !at; i++) if (others[i]) at = dlsym(others[i], name);
    if (!at) at = dlsym(RTLD_DEFAULT, name);
    const size_t n = strlen(name);
    if (!at && n > 2 && !strcmp(name + n - 2, "64")) { // off_t is 64 bits in both
        char shorter[64];
        snprintf(shorter, sizeof shorter, "%.*s", (int)n - 2, name);
        at = dlsym(RTLD_DEFAULT, shorter);
    }
    if (at && data > 1 && !strncmp(name, "_Z", 2)) one_copy((uint64_t)(uintptr_t)at, data, bytes);
    return (uint64_t)(uintptr_t)at;
}

// ISO_SCENE=<file>: the scene of each frame, one after another, to draw elsewhere (viewer --live); 200 MB at most.
static FILE* scene_file;
static void (*scene_to)(const LiveFrame*, const LiveLists*);
static void write_scene(void) {
    static double spent, most;
    static uint32_t frames;
    static uint64_t written;
    LiveFrame f;
    LiveLists l;
    struct timespec a, b;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &a);
    const int there = scene_read(&f, &l);
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &b);
    if (!there) return;
    const double ms = (double)(b.tv_sec - a.tv_sec) * 1e3 + (double)(b.tv_nsec - a.tv_nsec) / 1e6;
    spent += ms, most = ms > most ? ms : most;
    if (++frames % 300 == 0) { SAY("scene: %u objects, %u changed, %u gone; reading %.2f ms, at most %.2f; %s\n", f.objects, f.changed, f.removed, spent / 300, most, f.level); spent = most = 0; }
    if (scene_to) scene_to(&f, &l);
    if (player_wheel) player_wheel(f.wheel != 0);
    times_scene();
    if (!scene_file) return;
    written += fwrite(&f, 1, sizeof f, scene_file) + fwrite(l.changed, 1, f.changed * sizeof *l.changed, scene_file) + fwrite(l.removed, 1, f.removed * sizeof *l.removed, scene_file) +
               fwrite(l.bones, 1, f.bones * 48ul, scene_file) + fwrite(l.parts, 1, f.parts * sizeof *l.parts, scene_file) + fwrite(l.clouds, 1, f.clouds * sizeof *l.clouds, scene_file) + fwrite(l.puffs, 1, f.puffs * sizeof *l.puffs, scene_file);
    if (written > 200000000) fclose(scene_file), scene_file = NULL;
}

static double (*own_paused_for)(void); // ms the game's main thread has waited for its others (quest.c)
static void (*headset_leads)(void);    // the window's frames need no pace of their own then (quest_sdl.c)
static void frame_begins(void) {
    static int looked;
    if (!looked) looked = 1, headset_leads = others[1] ? (void (*)(void))dlsym(others[1], "player_led") : NULL, own_paused_for = (double (*)(void))dlsym(RTLD_DEFAULT, "guest_paused");
    times_end(own_paused_for ? own_paused_for() : 0);
    own_wait();
    times_begin();
    if (headset_leads) headset_leads();
    jump_frame(), sounds_frame();
}
static int other_saves(void) {
    char path[4200];
    snprintf(path, sizeof path, "%s/libsteam_api.so", folder);
    void* const library = dlopen(path, RTLD_NOW);
    int (*const aside)(void) = library ? (int (*)(void))dlsym(library, "standin_saves_aside") : NULL;
    return aside && aside();
}
// The game's mixer (Wwise) asks its sound card how many speakers there are, and mixes for as many: Feral's stand-in for XAudio2 always says two.
// For our ears (quest_ears.c) it is to be all eight. (0x1d07f50 GetDeviceDetails, 0x1d08080 CreateMasteringVoice: docs/RECOMP.md, "Sound")
static uint64_t* (*third_given)(void);
static _Thread_local uint64_t details;
static void speakers_asked(void) { details = *third_given(); }
static void speakers_told(void) {
    if (!details) return;
    *(uint16_t*)(uintptr_t)(details + 0x406) = 8, *(uint32_t*)(uintptr_t)(details + 0x418) = 0x63f; // WAVEFORMATEXTENSIBLE's channels, and which
}
static void speakers_made(void) { uint64_t* const channels = third_given(); if (!(uint32_t)*channels) *channels = 8; } // (0: as many as there are)

__attribute__((visibility("default"))) int game_run(int count, char** given, void (*to)(const LiveFrame*, const LiveLists*)) {
    scene_to = to;
    if (count < 3) return dprintf(2, "quest_run <folder> <binary> [arguments]\n"), 2;
    setvbuf(stdout, NULL, _IOLBF, 0);
    mallopt(M_BIONIC_SET_HEAP_TAGGING_LEVEL, M_HEAP_TAGGING_LEVEL_NONE); // x86-64 code may use the top byte itself
    char path[512];
    snprintf(path, sizeof path, "%s/libgnustl_shared.so", given[1]);
    if (!(cxx = dlopen(path, RTLD_NOW | RTLD_GLOBAL))) return SAY("%s\n", dlerror()), 1;
    if (!realpath(given[1], folder) || !realpath(given[2], game)) return SAY("no such folder\n"), 1;
    dlopen("libz.so", RTLD_NOW | RTLD_GLOBAL);
    static const char* const more[] = {"libopen.so", "libplayer.so"}; // tools/recomp/libraries.sh; runtime/quest_sdl.c
    for (int i = 0; i < 2; i++) {
        snprintf(path, sizeof path, "%s/%s", given[1], more[i]);
        if (!(others[i] = dlopen(path, RTLD_NOW | RTLD_GLOBAL))) SAY("%s\n", dlerror());
    }
    snprintf(path, sizeof path, "%s/lifted.so", given[1]);
    void* const lifted = dlopen(path, RTLD_NOW | RTLD_GLOBAL);
    if (!lifted) return SAY("%s\n", dlerror()), 1;
    call = (__typeof__(call))dlsym(lifted, "guest_call"), thread_at = (uint64_t (*)(void))dlsym(lifted, "guest_thread_at"), tid = (__typeof__(tid))dlsym(lifted, "guest_tid");
    letters();
    if (others[1]) player_opened = (void (*)(const char*))dlsym(others[1], "player_opened");
    if (others[1]) player_presses = (unsigned (*)(void))dlsym(others[1], "player_presses");
    if (others[1]) player_wheel = (void (*)(int))dlsym(others[1], "player_wheel");
    if (others[1]) scene_films = (void (*)(const LiveFilm*, int))dlsym(others[1], "player_films_in");
    files_named = getenv("ISO_FILES") != NULL;
    #define IN_LIFTED(name) ((__typeof__(name)*)dlsym(lifted, #name))
    // (All of them under 0x12c00000, where Java's heap starts in an app.)
    // The game, and the libraries it comes with: at the addresses tools/recomp/image.py gives them. The one with a "-" is only data.
    static const struct { const char *code, *file; uint64_t base; } all[] = {
        {"lifted.so", "bin/AlienIsolation", 0}, {"libcf.so", "lib/x86_64/libCoreFoundation.so.476", 0x10000000}, {"libi18n.so", "lib/x86_64/libicui18n.so.51", 0x12000000},
        {"libuc.so", "lib/x86_64/libicuuc.so.51", 0x11000000}, {"-", "lib/x86_64/libicudata.so.51", 0x8000000}};
    for (unsigned i = 0; i < sizeof all / sizeof *all; i++) {
        const GuestImage* code = NULL;
        if (*all[i].code != '-') {
            snprintf(path, sizeof path, "%s/%s", given[1], all[i].code);
            void* const library = dlopen(path, RTLD_NOW);
            if (!library || !(code = dlsym(library, "guest_image"))) return SAY("%s\n", dlerror()), 1;
        }
        snprintf(path, sizeof path, "%s/%s", given[2], all[i].file);
        if (!IN_LIFTED(guest_map)(path, all[i].base, code)) return 1;
    }
    if (!IN_LIFTED(guest_link)(resolve, getenv("ISO_GO_ON") != NULL)) return 1;
    first_given = IN_LIFTED(guest_first);
    if (!film_decoder_begin(others[0])) SAY("films: by the game's own decoder\n");
    if (player_presses && !IN_LIFTED(guest_around)(0x1917e90, film_step, NULL)) return SAY("no film step\n"), 1;
    int (*const speakers)(void) = others[1] ? (int (*)(void))dlsym(others[1], "player_speakers") : NULL;
    if (speakers && speakers() == 8) {
        third_given = IN_LIFTED(guest_third);
        if (!third_given || !IN_LIFTED(guest_around)(0x1d07f50, speakers_asked, speakers_told) || !IN_LIFTED(guest_around)(0x1d08080, speakers_made, NULL)) return SAY("no speakers\n"), 1;
        own_ears((void (*)(double, double, int))dlsym(others[1], "player_looks"));
        // And each sound by itself, from where it is, and what the walls give back of it (quest_room.c, quest_ears.c).
        void (*const mixes)(int, int, const uint64_t[5]) = (void (*)(int, int, const uint64_t[5]))dlsym(others[1], "player_mixes");
        int (*const walls_wanted)(void) = (int (*)(void))dlsym(others[1], "player_wants_walls");
        if (mixes) IN_LIFTED(guest_watch)(mixes);
        if (walls_wanted) own_walls((void (*)(const float[6]))dlsym(others[1], "player_walls"), walls_wanted, IN_LIFTED(guest_call));
    }

    if (getenv("ISO_SCENE") || scene_to) {
        if (!steps_begin(IN_LIFTED(guest_around), IN_LIFTED(guest_instead), IN_LIFTED(guest_call))) return 1;
        if (!getenv("ISO_OWN_PACE") && !IN_LIFTED(guest_around)(0xb99a30, frame_begins, NULL)) return SAY("no START_NEXT_FRAME\n"), 1;
        if (!IN_LIFTED(guest_around)(0xc28c30, own_view_step, NULL) || !IN_LIFTED(guest_around)(0xb99a60, own_view_look, NULL) || !IN_LIFTED(guest_around)(0xbf98f0, own_view_look, NULL)) return SAY("no camera steps\n"), 1; // (docs/SCENE.md)
        if (!IN_LIFTED(guest_around)(0xc269f0, own_uses, own_uses_after)) return SAY("no choice of what is used\n"), 1; // (docs/SCENE.md: the step that calls 0xc25ee0, as that is never called through a pointer)
        terminal_begin(IN_LIFTED(guest_call_with)), ladder_begin(IN_LIFTED(guest_call_with));
        carried_begin(IN_LIFTED(guest_call_with), IN_LIFTED(guest_floats)), wheel_begin(first_given);
        if (!IN_LIFTED(guest_around)(0xd06d70, wheel_says, wheel_said)) return SAY("no wheel of what she carries\n"), 1;
        jump_begin(IN_LIFTED(guest_call_with), other_saves);
        sounds_begin(IN_LIFTED(guest_call_with));
        if (!IN_LIFTED(guest_around)(0xd000c0, terminal_roll, terminal_rolled) || !IN_LIFTED(guest_instead)(0xcd5270, NULL) || !IN_LIFTED(guest_instead)(0xcd5660, NULL)) return SAY("no terminals\n"), 1; // (docs/SCENE.md)
        if (getenv("ISO_SCENE")) scene_file = fopen(getenv("ISO_SCENE"), "wb");
        if (!IN_LIFTED(guest_around)(0xb99fa0, NULL, write_scene)) return SAY("no SORT_MAIN_RENDER_LIST\n"), 1; // (docs/SCENE.md)
    }

    // Its start: the constructors of its globals, then main, as __libc_start_main is given them.
    struct timespec a, b;
    clock_gettime(CLOCK_MONOTONIC, &a);
    extern char** environ;
    IN_LIFTED(guest_construct)(count - 2, given + 2, environ, getenv("ISO_VERBOSE") != NULL);
    clock_gettime(CLOCK_MONOTONIC, &b);
    SAY("constructed, %.1f ms\n", (double)(b.tv_sec - a.tv_sec) * 1e3 + (double)(b.tv_nsec - a.tv_nsec) / 1e6);
    if (getenv("ISO_INIT")) _exit(0);
    // (it starts in its own folder, by its own name, as from its launcher)
    snprintf(path, sizeof path, "%s/bin", game);
    if (chdir(path)) return SAY("no %s\n", path), 1;
    setenv("SteamAppId", "214490", 1); // (as Steam's launcher does; whether it is owned is for tools/steam/standin.c to say)
    static char name[] = "./AlienIsolation";
    given[2] = name;
    const int code = (int)call(0x4eb810, (uint64_t)count - 2, (uint64_t)(uintptr_t)(given + 2), (uint64_t)(uintptr_t)environ);
    SAY("main ended: %d\n", code);
    _exit(code);
}

#ifndef ISO_LIBRARY
int main(int count, char** given) { return game_run(count, given, NULL); }
#endif
