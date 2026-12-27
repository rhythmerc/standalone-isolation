// Runs lifted code on the headset: linked with all of it into lifted.so, which runtime/quest_run.c loads. Maps the player's own
// binary at its address, for its data; its x86 code is never run. Where each function starts an ARM jump is written instead, so
// that a library that is given such an address (a callback, a method in a table) comes to the lifted function.
//
// Two stacks a thread: the thread's own for the C functions, and one for the game's rsp.
#define _GNU_SOURCE
#pragma GCC visibility push(default) // (the libraries' lifted code calls these too)
#include "guest.h"
#pragma GCC visibility pop
#include "unaligned.h"
#include "quest.h"
#include <dlfcn.h>
#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#include <unwind.h>

#define SAY(...) dprintf(2, "lifted: " __VA_ARGS__)
_Static_assert(offsetof(CPU, xmm) == 184 && offsetof(CPU, r8) == 64, "CPU's layout");

// ---- the binaries: the game, then the libraries it comes with ----
typedef struct {
    uint64_t base, low, high, text, size, plt[2];
    void (*const* lifted)(CPU*);
    uint64_t* bits; // from an address to its lifted function (as in pc.c)
    uint32_t* before;
    const GuestImage* code;
    const Elf64_Dyn* dynamic;
    const Elf64_Sym* symbols;
    const char* names;
    const uint32_t* hash;
} Binary;
static Binary binaries[8];
static int binary_count;

static __attribute__((always_inline)) inline int find(const Binary* b, uint64_t to) {
    const uint64_t at = to - b->text, word = b->bits[at / 64], bit = 1ull << (at % 64);
    return word & bit ? (int)(b->before[at / 64] + (uint32_t)__builtin_popcountll(word & (bit - 1))) : -1;
}
static const Binary* holding(uint64_t to) {
    for (int i = 0; i < binary_count; i++) if (to - binaries[i].text < binaries[i].size) return &binaries[i];
    return NULL;
}

// ---- a thread ----
enum { STACK = GUEST_STACK, TLS = 0x710, MISSING = 0x10000 };
SHARED __thread uint64_t guest_thread; // what fs:0 is; the game's thread-local variables end there
SHARED __thread uint16_t guest_x87_control = 0x37F;
// A thread's own, above what the game keeps at fs:0. `free`: the game's stack, below which nothing is used.
typedef struct { uint64_t free, last_calls[8]; unsigned last_call; } Thread;
static inline Thread* thread_of(uint64_t rsp) { return (Thread*)(uintptr_t)((rsp | (STACK - 1)) + 1 - GUEST_TOP + 1024); }
static __thread uint32_t csr = 0x1f80;
static pthread_key_t ends;

static void thread_end(void* block) { // The game's own ends of a thread may come after this one: its stack goes in the last round.
    static __thread int rounds;
    if (++rounds < PTHREAD_DESTRUCTOR_ITERATIONS && !pthread_setspecific(ends, block)) return;
    munmap(block, STACK);
    guest_thread = 0;
}
static void thread_start(void) {
    uint8_t* const twice = mmap(NULL, 2 * STACK, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (twice == MAP_FAILED) abort();
    uint8_t* const block = (uint8_t*)(((uintptr_t)twice + STACK - 1) & ~(uintptr_t)(STACK - 1)); // (and what is around it given back)
    if (block > twice) munmap(twice, (size_t)(block - twice));
    munmap(block + STACK, (size_t)(twice + STACK - block));
    mprotect(block, 4096, PROT_NONE);
    guest_thread = (uint64_t)(uintptr_t)block + STACK - GUEST_TOP;
    *(uint64_t*)guest_thread = *(uint64_t*)(guest_thread + 16) = guest_thread;
    *(uint64_t*)(guest_thread + 40) = 0x5bd1e995a7c3f100; // the stack protector's
    thread_of(guest_thread)->free = guest_thread - 4096;
    pthread_setspecific(ends, block);
}

// ---- out to ARM code: System V's arguments to AAPCS64's. The first six whole numbers and eight floats are in the same order; the
// seventh and eighth are on the one's stack and in the other's registers. ----
void iso_call_native(CPU* c, uint64_t to);
__asm__(
".text\n.type iso_call_native, %function\niso_call_native:\n"
" stp x29, x30, [sp, #-32]!\n mov x29, sp\n str x19, [sp, #16]\n mov x19, x0\n mov x17, x1\n sub sp, sp, #128\n"
" ldr x9, [x19, #32]\n ldp x6, x7, [x9, #8]\n add x9, x9, #24\n"
" ldp q0, q1, [x9]\n stp q0, q1, [sp]\n ldp q0, q1, [x9, #32]\n stp q0, q1, [sp, #32]\n"
" ldp q0, q1, [x9, #64]\n stp q0, q1, [sp, #64]\n ldp q0, q1, [x9, #96]\n stp q0, q1, [sp, #96]\n"
" add x10, x19, #184\n ldp q0, q1, [x10]\n ldp q2, q3, [x10, #32]\n ldp q4, q5, [x10, #64]\n ldp q6, q7, [x10, #96]\n"
" ldp x0, x3, [x19]\n ldr x2, [x19, #16]\n ldp x1, x4, [x19, #48]\n" // (rax, rcx; rdx; rsi, rdi)
" mov x0, x4\n ldp x4, x5, [x19, #64]\n"
" blr x17\n"
" str x0, [x19]\n str x1, [x19, #16]\n add x10, x19, #184\n stp q0, q1, [x10]\n"
" ldr x9, [x19, #32]\n add x9, x9, #8\n str x9, [x19, #32]\n"
" mov sp, x29\n ldr x19, [sp, #16]\n ldp x29, x30, [sp], #32\n ret\n"
// ---- in from ARM code: x16 is the game's function ----
".type iso_enter, %function\niso_enter:\n"
" stp x29, x30, [sp, #-240]!\n mov x29, sp\n"
" stp x0, x1, [sp, #16]\n stp x2, x3, [sp, #32]\n stp x4, x5, [sp, #48]\n stp x6, x7, [sp, #64]\n str x8, [sp, #80]\n"
" stp q0, q1, [sp, #96]\n stp q2, q3, [sp, #128]\n stp q4, q5, [sp, #160]\n stp q6, q7, [sp, #192]\n"
" add x0, sp, #16\n mov x1, x16\n add x2, sp, #240\n bl iso_enter_c\n"
" ldp x0, x1, [sp, #16]\n ldp q0, q1, [sp, #96]\n ldp x29, x30, [sp], #240\n ret\n");
void iso_enter(void);

// ISO_CALLS=1: each call out, its thread, where it returns to, and its first two arguments, as text where they look like it.
static int calls_named;
static const char* text_at(uint64_t at, char* to, int room) {
    unsigned char page;
    if (at < 0x10000 || at >> 47 || mincore((void*)(uintptr_t)(at & ~4095ull), 4096, &page)) return "";
    const char* const from = (const char*)(uintptr_t)at;
    int n = 0;
    while (n < room - 1 && ((at + (uint64_t)n) & 4095 || !n) && from[n] >= 32 && from[n] < 127) to[n] = from[n], n++;
    to[n] = 0;
    return n > 2 ? to : "";
}
static void name_call(const CPU* c, uint64_t to) {
    static uint64_t dull[4]; // called too often to be worth a line
    static const char* const names[] = {"pthread_mutex_lock", "pthread_mutex_unlock", "free", "malloc"};
    Dl_info d = {0};
    dladdr((void*)(uintptr_t)to, &d);
    if (d.dli_sname) for (int i = 0; i < 4; i++) if (dull[i] == to || !strcmp(d.dli_sname, names[i])) { dull[i] = to; return; }
    if (!d.dli_sname && d.dli_fname && strstr(d.dli_fname, "/libc.so")) return; // (copies and comparisons, by the kind of processor)
    if (d.dli_sname && (!strncmp(d.dli_sname, "_Zn", 3) || !strncmp(d.dli_sname, "_Zd", 3) || !strncmp(d.dli_sname, "mem", 3) || !strncmp(d.dli_sname, "str", 3))) return;
    char a[72], b[72];
    dprintf(2, "%d %lx %s+%lx (%lx \"%s\", %lx \"%s\", %lx)\n", gettid(), (unsigned long)*(const uint64_t*)(uintptr_t)c->rsp, d.dli_sname ? d.dli_sname : d.dli_fname ? d.dli_fname : "?",
            (unsigned long)(to - (uint64_t)(uintptr_t)(d.dli_sname ? d.dli_saddr : d.dli_fbase)), (unsigned long)c->rdi, text_at(c->rdi, a, sizeof a), (unsigned long)c->rsi, text_at(c->rsi, b, sizeof b), (unsigned long)c->rdx);
}
static void out(CPU* c, uint64_t to) {
    if (__builtin_expect(calls_named, 0)) name_call(c, to);
    Thread* const me = thread_of(c->rsp);
    me->last_calls[me->last_call++ % 8] = to;
    const uint64_t was = me->free;
    me->free = c->rsp;
    iso_call_native(c, to);
    me->free = was;
}

__attribute__((used)) void iso_enter_c(uint64_t* saved, uint64_t to, const uint64_t* stacked) {
    if (!guest_thread) thread_start();
    Thread* const me = thread_of(guest_thread);
    CPU c;
    memset(&c, 0, sizeof c);
    c.rdi = saved[0], c.rsi = saved[1], c.rdx = saved[2], c.rcx = saved[3], c.r8 = saved[4], c.r9 = saved[5], c.rax = 8;
    memcpy(c.xmm, saved + 10, 8 * 16);
    c.mxcsr = csr;
    uint64_t* const top = (uint64_t*)(uintptr_t)((me->free - 128) & ~15ull) - 10; // (below what the caller may use under its rsp)
    top[0] = saved[6], top[1] = saved[7];
    memcpy(top + 2, stacked, 64);
    top[-1] = 0; // where it would return to
    c.rsp = (uint64_t)(uintptr_t)(top - 1);
    const uint64_t was = me->free;
    dispatch(&c, to);
    me->free = was;
    saved[0] = c.rax, saved[1] = c.rdx;
    memcpy(saved + 10, c.xmm, 2 * 16);
}
uint64_t guest_thread_at(void) { if (!guest_thread) thread_start(); return guest_thread; }
uint64_t guest_call(uint64_t to, uint64_t a, uint64_t b, uint64_t c) {
    uint64_t saved[26] = {a, b, c}, none[8] = {0};
    iso_enter_c(saved, to, none);
    return saved[0];
}

static _Thread_local float first_floats[2];
void guest_floats(float a, float b) { first_floats[0] = a, first_floats[1] = b; }
uint64_t guest_call_with(uint64_t to, const uint64_t with[8]) {
    uint64_t saved[26] = {0}, none[8] = {0};
    memcpy(saved, with, 64);
    memcpy(saved + 10, &first_floats[0], 4), memcpy(saved + 12, &first_floats[1], 4), first_floats[0] = first_floats[1] = 0;
    iso_enter_c(saved, to, none);
    return saved[0];
}

// ---- when it goes wrong ----
static _Unwind_Reason_Code each(struct _Unwind_Context* at, void* left) {
    Dl_info d = {0};
    const uint64_t pc = _Unwind_GetIP(at);
    dladdr((void*)(uintptr_t)pc, &d);
    dprintf(2, " %#lx", (unsigned long)(pc - (uint64_t)(uintptr_t)d.dli_fbase));
    return --*(int*)left ? _URC_NO_REASON : _URC_END_OF_STACK;
}
static void trail(void) {
    static int telling;
    if (__atomic_exchange_n(&telling, 1, __ATOMIC_SEQ_CST)) pause(); // (another thread is telling, and then ends it all)
    char name[32] = "";
    pthread_getname_np(pthread_self(), name, sizeof name);
    dprintf(2, "thread %d, %s\n", gettid(), name);
    if (!guest_thread) return;
    const Thread* const me = thread_of(guest_thread);
    for (unsigned i = 0; i < 8 && i < me->last_call; i++) {
        Dl_info d = {0};
        dladdr((void*)(uintptr_t)me->last_calls[(me->last_call - 1 - i) % 8], &d);
        dprintf(2, "%s %s", i ? "," : "last calls out:", d.dli_sname ? d.dli_sname : "?");
    }
    // The game's own stack, from where it last called out: what looks like a place to return to (a call is before it).
    dprintf(2, "\ngame's stack:");
    const uint64_t* at = (const uint64_t*)(uintptr_t)(me->free & ~7ull);
    for (int i = 0, n = 0; at && i < 600 && n < 24 && ((uintptr_t)(at + i) & 0xfffff) ; i++) {
        const Binary* const b = holding(at[i]);
        if (!b || at[i] < b->text + 8) continue;
        const uint8_t* const p = (const uint8_t*)(uintptr_t)at[i];
        if (p[-5] == 0xe8 || p[-6] == 0xff || p[-3] == 0xff || p[-2] == 0xff) dprintf(2, " %lx", (unsigned long)at[i]), n++;
    }
    int left = 48;
    dprintf(2, "\ntrail:");
    _Unwind_Backtrace(each, &left);
    dprintf(2, "\n");
}
__attribute__((noreturn)) static void stop(CPU* c, const char* what, uint64_t at) {
    SAY("%s at %#lx (rsp %#lx, rdi %#lx, rsi %#lx)\n", what, (unsigned long)at, (unsigned long)c->rsp, (unsigned long)c->rdi, (unsigned long)c->rsi);
    trail();
    _exit(134);
}
void guest_trap(CPU* c, uint64_t at, const char* what) { stop(c, what, at); }

// What has nothing here to answer it: its slot holds MISSING and its number.
enum { MOST = 1024 };
static const char* missing[MOST];
static uint32_t missed[MOST];
static int missing_count, go_on;

void dispatch(CPU* c, uint64_t to) {
    const Binary* const b = __builtin_expect(to - binaries[0].text < binaries[0].size, 1) ? binaries : holding(to);
    if (b) {
        const int k = find(b, to);
        if (__builtin_expect(k >= 0, 1)) b->lifted[k](c);
        else if (to >= b->plt[0] && to < b->plt[1]) dispatch(c, *(const uint64_t*)(uintptr_t)(to + 8)); // (as guest_link leaves a stub)
        else stop(c, "no function starts", to);
        return;
    }
    if (to - MISSING < MOST) {
        const char* name = missing[to - MISSING];
        if (!go_on) { SAY("%s is not there yet\n", name); stop(c, "missing", to); }
        if (!missed[to - MISSING]++) SAY("%s is not there yet: 0\n", name);
        c->rax = 0;
        return;
    }
    if (to < 4096) stop(c, "a call to nothing", to);
    out(c, to);
}

// Someone of ours is told of the calls to a few of the game's functions, however they are called (tools/recomp/lift_all.py, WATCHED), with the first four
// they are given and the stack pointer. They change nothing but what those point at.
static void (*watching)(int which, int after, const uint64_t with[5]);
void guest_watch(void (*by)(int which, int after, const uint64_t with[5])) { __atomic_store_n(&watching, by, __ATOMIC_RELEASE); }
void guest_passing(CPU* c, int which, int after) {
    void (*const by)(int, int, const uint64_t[5]) = __atomic_load_n(&watching, __ATOMIC_ACQUIRE);
    if (by) by(which, after, (const uint64_t[5]){c->rdi, c->rsi, c->rdx, c->rcx, c->rsp});
}

// Something of ours before and after some of the game's functions, where they are called through a pointer.
enum { MOST_AROUND = 100 };
static struct { void (*original)(CPU*); void (*before)(void); void (*after)(void); } around[MOST_AROUND + 10]; // (numbered from 10)
static int arounds;
static _Thread_local uint64_t first;
uint64_t guest_first(void) { return first; }
static _Thread_local uint64_t* third;
uint64_t* guest_third(void) { return third; }
// What of ours the game's code comes to may call the game again: that goes below what the code has on its stack.
static void ours(CPU* c, void (*what)(void)) {
    if (!what) return;
    Thread* const me = thread_of(c->rsp);
    const uint64_t was = me->free;
    me->free = c->rsp;
    what();
    me->free = was;
}
static void go_around(CPU* c, int i) {
    first = c->rdi, third = &c->rdx;
    ours(c, around[i].before);
    around[i].original(c);
    ours(c, around[i].after);
}
#define AROUND(i) static void around_##i(CPU* c) { go_around(c, i); }
#define TEN(t) AROUND(t##0) AROUND(t##1) AROUND(t##2) AROUND(t##3) AROUND(t##4) AROUND(t##5) AROUND(t##6) AROUND(t##7) AROUND(t##8) AROUND(t##9)
#define TENS(t) around_##t##0, around_##t##1, around_##t##2, around_##t##3, around_##t##4, around_##t##5, around_##t##6, around_##t##7, around_##t##8, around_##t##9
TEN(1) TEN(2) TEN(3) TEN(4) TEN(5) TEN(6) TEN(7) TEN(8) TEN(9) TEN(10)
static void nothing(CPU* c) { c->rax = 0; }
static void (*other_way[10])(void);
#define OTHER(i) static void other_##i(CPU* c) { const CPU was = *c; ours(c, other_way[i]); *c = was, c->rax = 0; }
OTHER(0) OTHER(1) OTHER(2) OTHER(3)
int guest_around(uint64_t to, void (*before)(void), void (*after)(void)) {
    static void (*const slots[MOST_AROUND])(CPU*) = {TENS(1), TENS(2), TENS(3), TENS(4), TENS(5), TENS(6), TENS(7), TENS(8), TENS(9), TENS(10)};
    Binary* const b = binaries;
    const int k = to - b->text < b->size ? find(b, to) : -1;
    if (k < 0 || arounds == MOST_AROUND) return 0;
    void (**const own)(CPU*) = malloc(b->code->count * sizeof *own);
    if (!own) return 0;
    memcpy(own, b->lifted, b->code->count * sizeof *own);
    around[arounds + 10].original = own[k], around[arounds + 10].before = before, around[arounds + 10].after = after;
    own[k] = slots[arounds++];
    b->lifted = own;
    return 1;
}
// The game's function there does something else from now on, or nothing (NULL), and gives 0: for what only its own picture needs.
int guest_instead(uint64_t to, void (*other)(void)) {
    static void (*const ways[])(CPU*) = {other_0, other_1, other_2, other_3};
    static unsigned used;
    Binary* const b = binaries;
    const int k = to - b->text < b->size ? find(b, to) : -1;
    if (k < 0 || (other && used == sizeof ways / sizeof *ways)) return 0;
    void (**const own)(CPU*) = malloc(b->code->count * sizeof *own);
    if (!own) return 0;
    memcpy(own, b->lifted, b->code->count * sizeof *own);
    if (other) other_way[used] = other;
    own[k] = other ? ways[used++] : nothing;
    b->lifted = own;
    return 1;
}
void call_import(CPU* c, uint64_t slot) { dispatch(c, *(uint64_t*)(uintptr_t)slot); }

// The game takes the thread whose number is the process's for its main one: in an app that is another thread than what runs its main.
static int main_thread;
int guest_tid(void) { const int t = gettid(); return t == main_thread ? getpid() : t; }

// ---- the system's instructions ----
// The game waits for its other threads by turning on the spot. A short wait stays that; one over 0.1 ms sleeps between looks.
static __thread uint64_t paused_for; // ticks
double guest_paused(void) {
    uint64_t second;
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(second));
    return (double)paused_for * 1e3 / (double)second;
}
void guest_pause(void) {
    static __thread uint64_t from, last;
    uint64_t t, second;
    __asm__ volatile("yield; mrs %0, cntvct_el0; mrs %1, cntfrq_el0" : "=r"(t), "=r"(second));
    if (t - last > second / 50000) from = t; // (20 us since the last: another wait)
    else paused_for += t - last;
    last = t;
    if (t - from < second / 10000) return;
    const struct timespec nap = {0, 50000};
    nanosleep(&nap, NULL);
    __asm__ volatile("mrs %0, cntvct_el0" : "=r"(last));
    paused_for += last - t;
}
void guest_cpuid(CPU* c) {
    const uint32_t leaf = (uint32_t)c->rax;
    c->rax = c->rbx = c->rcx = c->rdx = 0;
    if (leaf == 0) c->rax = 1, c->rbx = 0x756e6547, c->rdx = 0x49656e69, c->rcx = 0x6c65746e;
    // SSE to 4.2, popcnt, cmpxchg16b, MMX, tsc, cmov: what the lifter has. No AVX.
    if (leaf == 1) c->rax = 0x206a7, c->rcx = 1 | 1 << 9 | 1 << 13 | 1 << 19 | 1 << 20 | 1 << 23, c->rdx = 1 | 1 << 4 | 1 << 8 | 1 << 15 | 1 << 23 | 1 << 24 | 1 << 25 | 1 << 26;
}
uint32_t guest_getcsr(void) { return csr; }
void guest_mxcsr(CPU* c) {
    csr = c->mxcsr;
    uint64_t v;
    __asm__("mrs %0, fpcr" : "=r"(v));
    static const uint8_t rounding[4] = {0, 2, 1, 3}; // (up and down the other way round)
    v = (v & ~(7ull << 22)) | (uint64_t)rounding[csr >> 13 & 3] << 22 | (csr & 0x8040 ? 1ull << 24 : 0);
    __asm__ volatile("msr fpcr, %0" :: "r"(v));
}
void guest_syscall(CPU* c) { // by x86-64's numbers; its crash reporter makes them itself
    const uint64_t which = c->rax;
    long r = -ENOSYS;
    if (which == 13 || which == 14 || which == 131) r = 0; // rt_sigaction, rt_sigprocmask, sigaltstack: faults are ours
    else if (which == 39) r = getpid();
    else if (which == 186) r = guest_tid();
    else if (which == 202) { r = syscall(SYS_futex, c->rdi, c->rsi, c->rdx, c->r10, c->r8, c->r9); if (r < 0) r = -errno; }
    else SAY("system call %lu is not there\n", (unsigned long)which);
    c->rax = (uint64_t)r;
}

// ---- setjmp and longjmp (as in pc.c) ----
enum { JUMPS = 256 };
static __thread GuestJump* jumps;
static __thread CPU* jump_cpu[JUMPS];
GuestJump* guest_jump(CPU* c) {
    if (!jumps) jumps = calloc(JUMPS, sizeof *jumps);
    int k = 0;
    while (k < JUMPS && jumps[k].key && jumps[k].key != c->rdi) k++;
    if (k == JUMPS) stop(c, "too many setjmps", c->rdi);
    jumps[k].key = c->rdi, jump_cpu[k] = c;
    return &jumps[k];
}
void guest_longjmp(void* buffer, int value) {
    for (int k = 0; jumps && k < JUMPS && jumps[k].key; k++)
        if (jumps[k].key == (uint64_t)(uintptr_t)buffer) {
            jump_cpu[k]->rax = (uint64_t)(value ? value : 1);
            __builtin_longjmp(jumps[k].at, 1);
        }
    abort();
}

// ---- the start ----
// ISO_FAULTS=1: which instructions make an access across 16 bytes, each of which costs a signal (runtime/unaligned.h).
enum { PLACES = 1 << 15 };
static struct { uint64_t pc; uint32_t times; } places[PLACES];
static int faults_counted, settles = 1; // (ISO_FAULTS=2: every one of them, none settled)
static void count_fault(uint64_t pc) {
    for (uint32_t i = (uint32_t)(pc >> 2) * 2654435761u >> 17, n = 0; n < 64; n++, i = (i + 1) % PLACES) {
        uint64_t was = 0;
        if (places[i].pc == pc || __atomic_compare_exchange_n(&places[i].pc, &was, pc, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED) || was == pc) { __atomic_fetch_add(&places[i].times, 1, __ATOMIC_RELAXED); return; }
    }
}
static void name_faults(void) {
    Dl_info d = {0};
    dladdr((void*)(uintptr_t)name_faults, &d);
    for (int i = 0; i < PLACES; i++) if (places[i].times) dprintf(2, "fault %u %#lx\n", places[i].times, (unsigned long)(places[i].pc - (uint64_t)(uintptr_t)d.dli_fbase));
}
static void on_fault(int s, siginfo_t* info, void* context) {
    const uint64_t was = ((ucontext_t*)context)->uc_mcontext.pc;
    if (s == SIGBUS && finish_unaligned(info, context)) {
        if (faults_counted) count_fault(was);
        if (settles) settle_unaligned(was);
        return;
    }
    const mcontext_t* const m = &((ucontext_t*)context)->uc_mcontext;
    static __thread int again;
    if (again++) _exit(139);
    // A function whose start is not at a multiple of 16 has no jump: its x86 code was run.
    const Binary* const b = holding(m->pc);
    if (b && find(b, m->pc) >= 0) { again = 0; ((ucontext_t*)context)->uc_mcontext.regs[16] = m->pc; ((ucontext_t*)context)->uc_mcontext.pc = (uint64_t)(uintptr_t)iso_enter; return; }
    Dl_info d = {0};
    dladdr((void*)(uintptr_t)m->pc, &d);
    SAY("signal %d at %#lx (%s+%#lx), address %p\n", s, (unsigned long)m->pc, d.dli_fname ? d.dli_fname : "?", (unsigned long)(m->pc - (uint64_t)(uintptr_t)d.dli_fbase), info->si_addr);
    if (faults_counted) name_faults();
    trail();
    _exit(139);
}

int guest_map(const char* path, uint64_t base, const GuestImage* code) {
    Binary* const b = &binaries[binary_count];
    const int fd = open(path, O_RDONLY | O_CLOEXEC);
    Elf64_Ehdr head;
    if (fd < 0 || pread(fd, &head, sizeof head, 0) != sizeof head) return SAY("%s cannot be read\n", path), 0;
    Elf64_Phdr parts[16];
    if (head.e_phnum > 16 || pread(fd, parts, sizeof *parts * head.e_phnum, (off_t)head.e_phoff) < 0) return 0;
    b->base = base, b->low = ~0ull, b->code = code;
    for (int i = 0; i < head.e_phnum; i++) if (parts[i].p_type == PT_LOAD) {
        const uint64_t at = base + parts[i].p_vaddr;
        if (at < b->low) b->low = at & ~4095ull;
        if (at + parts[i].p_memsz > b->high) b->high = (at + parts[i].p_memsz + 4095) & ~4095ull;
    }
    // (and a page after it, for the jumps)
    if (mmap((void*)(uintptr_t)b->low, b->high - b->low + 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != (void*)(uintptr_t)b->low)
        return SAY("%s: its addresses are taken\n", path), 0;
    for (int i = 0; i < head.e_phnum; i++) {
        if (parts[i].p_type == PT_DYNAMIC) b->dynamic = (const Elf64_Dyn*)(uintptr_t)(base + parts[i].p_vaddr);
        if (parts[i].p_type != PT_LOAD) continue;
        for (uint64_t done = 0; done < parts[i].p_filesz;) {
            const ssize_t n = pread(fd, (void*)(uintptr_t)(base + parts[i].p_vaddr + done), parts[i].p_filesz - done, (off_t)(parts[i].p_offset + done));
            if (n <= 0) return SAY("%s ends early\n", path), 0;
            done += (uint64_t)n;
        }
    }
    close(fd);
    for (const Elf64_Dyn* d = b->dynamic; d->d_tag; d++) {
        if (d->d_tag == DT_SYMTAB) b->symbols = (const Elf64_Sym*)(uintptr_t)(base + d->d_un.d_ptr);
        if (d->d_tag == DT_STRTAB) b->names = (const char*)(uintptr_t)(base + d->d_un.d_ptr);
        if (d->d_tag == DT_GNU_HASH) b->hash = (const uint32_t*)(uintptr_t)(base + d->d_un.d_ptr);
    }
    if (code) {
        b->text = code->text[0], b->size = code->text[1] - code->text[0], b->plt[0] = code->plt[0], b->plt[1] = code->plt[1];
        b->lifted = (void (*const*)(CPU*))code->lifted;
        const uint64_t words = b->size / 64 + 1;
        b->bits = calloc(words, 8), b->before = calloc(words, 4);
        for (uint32_t i = 0; i < code->count; i++) b->bits[(code->at[i] - b->text) / 64] |= 1ull << ((code->at[i] - b->text) % 64);
        for (uint64_t i = 1; i < words; i++) b->before[i] = b->before[i - 1] + (uint32_t)__builtin_popcountll(b->bits[i - 1]);
    }
    binary_count++;
    return 1;
}

static uint64_t symbol(const Binary* b, const char* name) {
    uint32_t h = 5381;
    for (const uint8_t* p = (const uint8_t*)name; *p; p++) h = h * 33 + *p;
    const uint32_t buckets = b->hash[0], first = b->hash[1], filter = b->hash[2];
    const uint32_t *const heads = b->hash + 4 + 2 * filter, *const chain = heads + buckets;
    for (uint32_t i = heads[h % buckets]; i >= first; i++) {
        const Elf64_Sym* const s = &b->symbols[i];
        if ((chain[i - first] | 1) == (h | 1) && s->st_shndx != SHN_UNDEF && !strcmp(b->names + s->st_name, name)) return b->base + s->st_value;
        if (chain[i - first] & 1) break;
    }
    return 0;
}
static uint64_t anywhere(const char* name, int from) {
    for (int i = from; i < binary_count; i++) {
        const uint64_t at = symbol(&binaries[i], name);
        if (at) return at;
    }
    return 0;
}

int guest_link(uint64_t (*resolve)(const char*, uint64_t, uint64_t), int keep_going) {
    go_on = keep_going;
    pthread_key_create(&ends, thread_end);
    // What the game copies out of the libraries last of all: their own pointers in it are right by then. Its address there is
    // everyone's: a name is looked for in the game first, as on the PC.
    for (int copies = 0; copies < 2; copies++)
        for (int n = 0; n < binary_count; n++) {
            const Binary* const b = &binaries[n];
            const Elf64_Rela* tables[2] = {0};
            uint64_t sizes[2] = {0};
            for (const Elf64_Dyn* d = b->dynamic; d->d_tag; d++) {
                if (d->d_tag == DT_RELA) tables[0] = (const Elf64_Rela*)(uintptr_t)(b->base + d->d_un.d_ptr);
                if (d->d_tag == DT_RELASZ) sizes[0] = d->d_un.d_val;
                if (d->d_tag == DT_JMPREL) tables[1] = (const Elf64_Rela*)(uintptr_t)(b->base + d->d_un.d_ptr);
                if (d->d_tag == DT_PLTRELSZ) sizes[1] = d->d_un.d_val;
            }
            for (int t = 0; t < 2; t++)
                for (uint64_t i = 0; i < sizes[t] / sizeof(Elf64_Rela); i++) {
                    const Elf64_Rela* const r = &tables[t][i];
                    const Elf64_Sym* const s = &b->symbols[ELF64_R_SYM(r->r_info)];
                    const char* const name = b->names + s->st_name;
                    const uint32_t type = ELF64_R_TYPE(r->r_info); // x86-64's: 1 64, 5 COPY, 6 GLOB_DAT, 7 JUMP_SLOT, 8 RELATIVE, 18 TPOFF64
                    uint64_t* const at = (uint64_t*)(uintptr_t)(b->base + r->r_offset);
                    if ((type == 5) != copies) continue;
                    if (type == 5) {
                        const uint64_t v = anywhere(name, 1), from = v ? v : resolve(name, (uint64_t)(uintptr_t)at, s->st_size);
                        if (from) memcpy(at, (const void*)(uintptr_t)from, s->st_size); else SAY("%s: no such data, left 0\n", name);
                    } else if (type == 8) *at = b->base + (uint64_t)r->r_addend;
                    else if (type == 18) *at = (uint64_t)-(int64_t)(TLS + (strcmp(name, "_ZSt11__once_call") ? 8 : 16)); // (thread_start's block has room below the game's)
                    else if (type == 1 || type == 6 || type == 7) {
                        uint64_t v = ELF64_ST_BIND(s->st_info) == STB_LOCAL ? b->base + s->st_value : symbol(binaries, name);
                        if (!v && s->st_shndx != SHN_UNDEF) v = b->base + s->st_value;
                        if (!v) v = resolve(name, ELF64_ST_TYPE(s->st_info) == STT_OBJECT, s->st_size);
                        if (!v) v = anywhere(name, 1);
                        if (!v && ELF64_ST_BIND(s->st_info) != STB_WEAK) {
                            if (missing_count == MOST) return SAY("too much is missing\n"), 0;
                            missing[missing_count] = name, v = MISSING + (uint64_t)missing_count++;
                        }
                        *at = v + (type == 1 && v ? (uint64_t)r->r_addend : 0);
                    } else return SAY("a relocation of type %u\n", type), 0;
                }
        }

    // The jumps: adr x16, here; b there. "There" is the page after the binary, within reach of all of its code.
    uint32_t plain = 0, all = 0;
    for (int n = 0; n < binary_count; n++) {
        const Binary* const b = &binaries[n];
        if (!b->code) continue;
        uint32_t* const there = (uint32_t*)(uintptr_t)b->high;
        there[0] = 0x58000051, there[1] = 0xd61f0220; // ldr x17, 8 on; br x17
        *(uint64_t*)(there + 2) = (uint64_t)(uintptr_t)iso_enter;
        const uint32_t *const starts = b->code->at, count = b->code->count;
        all += count;
        for (uint32_t i = 0; i < count; i++) {
            if (starts[i] % 16 || (i + 1 < count && starts[i + 1] - starts[i] < 8)) { plain++; continue; }
            uint32_t* const at = (uint32_t*)(uintptr_t)starts[i];
            at[0] = 0x10000010;
            at[1] = 0x14000000 | (uint32_t)(((b->high - (starts[i] + 4)) / 4) & 0x3FFFFFF);
        }
        // An import's stub may be what ARM code was given to call: it goes straight to what it stands for, which is kept after it.
        for (uint64_t stub = b->plt[0]; stub && stub + 16 <= b->plt[1]; stub += 16) {
            const uint64_t to = *(const uint64_t*)(uintptr_t)GUEST_SLOT(stub);
            uint32_t* const at = (uint32_t*)(uintptr_t)stub;
            at[0] = 0x58000050; // ldr x16, 8 on; then br x16, or for what is missing b there
            at[1] = to - MISSING < MOST ? 0x14000000 | (uint32_t)(((b->high - (stub + 4)) / 4) & 0x3FFFFFF) : 0xd61f0200;
            *(uint64_t*)(at + 2) = to;
        }
        const uint64_t lo = (b->plt[0] && b->plt[0] < b->text ? b->plt[0] : b->text) & ~4095ull, hi = (b->text + b->size + 4095) & ~4095ull;
        __builtin___clear_cache((char*)(uintptr_t)lo, (char*)(uintptr_t)hi);
        __builtin___clear_cache((char*)there, (char*)there + 16);
        if (mprotect(there, 4096, PROT_READ | PROT_EXEC) || mprotect((void*)(uintptr_t)lo, hi - lo, PROT_READ | PROT_EXEC)) return SAY("its code cannot be made to run\n"), 0;
    }

    static uint8_t alternate[65536];
    const stack_t other = {.ss_sp = alternate, .ss_size = sizeof alternate};
    sigaltstack(&other, NULL);
    struct sigaction a = {.sa_sigaction = on_fault, .sa_flags = SA_SIGINFO | SA_NODEFER | SA_ONSTACK};
    calls_named = getenv("ISO_CALLS") != NULL, faults_counted = getenv("ISO_FAULTS") != NULL;
    settles = !faults_counted || *getenv("ISO_FAULTS") != '2';
    const int caught[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGTRAP, SIGABRT};
    for (unsigned i = 0; i < sizeof caught / sizeof *caught; i++) sigaction(caught[i], &a, NULL);
    SAY("%u functions, %u without a jump; %d imports missing\n", all, plain, missing_count);
    return 1;
}

void guest_construct(int count, char** given, char** environment, int verbose) {
    main_thread = gettid();
    for (int n = binary_count - 1; n >= 0; n--) { // the libraries' first, and first what the others need
        const Binary* const b = &binaries[n];
        const uint64_t* list = NULL;
        uint64_t size = 0;
        for (const Elf64_Dyn* d = b->dynamic; d->d_tag; d++) {
            if (d->d_tag == DT_INIT_ARRAY) list = (const uint64_t*)(uintptr_t)(b->base + d->d_un.d_ptr);
            if (d->d_tag == DT_INIT_ARRAYSZ) size = d->d_un.d_val;
        }
        for (uint64_t i = 0; b->code && i < size / 8; i++) {
            if (verbose) SAY("constructor %d.%d: %#lx\n", n, (int)i, (unsigned long)list[i]);
            guest_call(list[i], (uint64_t)count, (uint64_t)(uintptr_t)given, (uint64_t)(uintptr_t)environment);
        }
        if (size) SAY("%d constructors of binary %d\n", (int)(size / 8), n);
    }
}
