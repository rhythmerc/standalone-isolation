// Runs a function of the player's binary on the CPU and its lifted C from the same state, and compares registers and
// memory. With a third argument it also records what the originals did; built for ARM64 it replays such a record with the
// lifted C alone. Either way the lifted C is timed, on the PC beside the originals. The image's data is read only here: a function that writes a global faults both ways and is not counted.
#define _GNU_SOURCE
#include "cpu64.h"
#include <fcntl.h>
#include <setjmp.h>
#include <signal.h>
#include "unaligned.h"
#include <stddef.h>
#include <stdio.h>
#include <sys/mman.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

typedef struct { uint64_t va; void (*lifted)(CPU*); void (*local)(CPU*); int rough; } Case; // local: its registers in locals; rough: uses rcpps or rsqrtps
typedef struct { uint64_t va, filesz, memsz, off; int flags; } Segment;
extern const Case cases[];
extern const int case_count;
extern const Segment segments[];
extern const int segment_count;

void dispatch(CPU* c, uint64_t to) { abort(); } // (a call through a pointer: none of these functions should get here)
void guest_pause(void) {}
int64_t g_image_delta = 0; // the image is mapped at its own address

enum { ARENA = 1 << 17, STACK = ARENA - 8192 };
static uint8_t *arena, start_mem[ARENA], native_mem[ARENA];
__thread uint16_t guest_x87_control = 0x37F; // (runtime/x87.h)
static sigjmp_buf escape;
static void on_signal(int s, siginfo_t* info, void* context) {
#ifdef __aarch64__
    const uint64_t was = ((ucontext_t*)context)->uc_mcontext.pc;
    if (s == SIGBUS && finish_unaligned(info, context)) { settle_unaligned(was); return; }
#endif
    (void)info, (void)context;
    siglongjmp(escape, s);
}
#ifdef __x86_64__
static uint64_t host_rsp __attribute__((used)), target __attribute__((used)); // the assembly's

// CPU's layout: rax rcx rdx rbx rsp rbp rsi rdi r8-r15 at 0..120, xmm at 184 (checked in main).
void run_native(CPU* c, uint64_t va);
extern const uint8_t native_return[]; // where the original returns to
static CPU* native_cpu __attribute__((used));
__asm__(
"run_native:\n push %rbx\n push %rbp\n push %r12\n push %r13\n push %r14\n push %r15\n"
" mov %rsp, host_rsp(%rip)\n mov %rdi, native_cpu(%rip)\n mov %rsi, target(%rip)\n mov %rdi, %rax\n"
" movups 184(%rax), %xmm0\n movups 200(%rax), %xmm1\n movups 216(%rax), %xmm2\n movups 232(%rax), %xmm3\n"
" movups 248(%rax), %xmm4\n movups 264(%rax), %xmm5\n movups 280(%rax), %xmm6\n movups 296(%rax), %xmm7\n"
" movups 312(%rax), %xmm8\n movups 328(%rax), %xmm9\n movups 344(%rax), %xmm10\n movups 360(%rax), %xmm11\n"
" movups 376(%rax), %xmm12\n movups 392(%rax), %xmm13\n movups 408(%rax), %xmm14\n movups 424(%rax), %xmm15\n"
" mov 8(%rax), %rcx\n mov 16(%rax), %rdx\n mov 24(%rax), %rbx\n mov 32(%rax), %rsp\n mov 40(%rax), %rbp\n"
" mov 48(%rax), %rsi\n mov 56(%rax), %rdi\n mov 64(%rax), %r8\n mov 72(%rax), %r9\n mov 80(%rax), %r10\n"
" mov 88(%rax), %r11\n mov 96(%rax), %r12\n mov 104(%rax), %r13\n mov 112(%rax), %r14\n mov 120(%rax), %r15\n"
" mov 0(%rax), %rax\n add $8, %rsp\n call *target(%rip)\n"
"native_return:\n mov %rax, target(%rip)\n mov native_cpu(%rip), %rax\n"
" mov %rcx, 8(%rax)\n mov %rdx, 16(%rax)\n mov %rbx, 24(%rax)\n mov %rbp, 40(%rax)\n mov %rsi, 48(%rax)\n"
" mov %rdi, 56(%rax)\n mov %r8, 64(%rax)\n mov %r9, 72(%rax)\n mov %r10, 80(%rax)\n mov %r11, 88(%rax)\n"
" mov %r12, 96(%rax)\n mov %r13, 104(%rax)\n mov %r14, 112(%rax)\n mov %r15, 120(%rax)\n"
" mov target(%rip), %rcx\n mov %rcx, 0(%rax)\n mov %rsp, 32(%rax)\n"
" movups %xmm0, 184(%rax)\n movups %xmm1, 200(%rax)\n movups %xmm2, 216(%rax)\n movups %xmm3, 232(%rax)\n"
" movups %xmm4, 248(%rax)\n movups %xmm5, 264(%rax)\n movups %xmm6, 280(%rax)\n movups %xmm7, 296(%rax)\n"
" movups %xmm8, 312(%rax)\n movups %xmm9, 328(%rax)\n movups %xmm10, 344(%rax)\n movups %xmm11, 360(%rax)\n"
" movups %xmm12, 376(%rax)\n movups %xmm13, 392(%rax)\n movups %xmm14, 408(%rax)\n movups %xmm15, 424(%rax)\n"
" mov host_rsp(%rip), %rsp\n pop %r15\n pop %r14\n pop %r13\n pop %r12\n pop %rbp\n pop %rbx\n ret\n"
"just_return:\n ret\n"
);
extern const uint8_t just_return[];
// After an original: what it may leave changed that the C around it counts on (MMX's hold on the x87 stack, rounding).
static void settle(void) { const uint32_t usual = 0x1f80; __asm__ volatile("cld\n fninit\n ldmxcsr %0" :: "m"(usual)); }
#endif

static uint64_t seed = 88172645463325252ull;
static uint64_t rnd(void) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return seed; }
static uint64_t pointer(void) { return (uint64_t)(uintptr_t)arena + (rnd() % (ARENA / 2) & ~15ull); }
static float small(void) { return (float)((double)(int64_t)rnd() / 9.3e18 * 100); }

// With local registers a function keeps to the calling convention and no more: rcx, rsi, rdi and r8 to r11 are left as they
// may be, and so are xmm2 up and the stack a function has given back (this much of it).
enum { DEAD = 16384 };
static int scratch(int i) { return i == 1 || i == 6 || i == 7 || (i >= 8 && i <= 11); }

// Stops a function that does not end, by CPU time: a busy machine does not count. 0: off.
static void watchdog(int ms) {
    struct itimerval t = {{0, 0}, {ms / 1000, ms % 1000 * 1000}};
    setitimer(ITIMER_PROF, &t, NULL);
}

// The same bytes, or a NaN in both places (as floats or as doubles): which NaN an operation gives depends on its operands'
// order, which C leaves open. *nans: told when only that made them the same.
static int alike(const uint8_t* a, const uint8_t* b, size_t bytes, int* nans) {
    for (size_t at = 0; at < bytes; at += 8) {
        if (!memcmp(a + at, b + at, 8)) continue;
        double da, db;
        float fa[2], fb[2];
        memcpy(&da, a + at, 8); memcpy(&db, b + at, 8);
        memcpy(fa, a + at, 8); memcpy(fb, b + at, 8);
        int same = da != da && db != db;
        if (!same) {
            same = 1;
            for (int i = 0; i < 2; i++) same &= !memcmp(&fa[i], &fb[i], 4) || (fa[i] != fa[i] && fb[i] != fb[i]);
        }
        if (!same) return 0;
        *nans = 1;
    }
    return 1;
}

#ifdef __x86_64__
enum { REPLAY = 0 };
#else
enum { REPLAY = 1 };
#endif
typedef struct { int which, run, changes, original_ps; uint64_t g[16]; uint8_t x[16][16]; } Run;
typedef struct { uint64_t at, value; } Change;

// The state a function starts from: the same for the same function and run, on any machine.
static CPU make_state(uint64_t va, int run) {
    seed = (va * 0x9E3779B97F4A7C15ull ^ (uint64_t)(run + 1) * 0xD1B54A32D192ED03ull) | 1;
    for (int i = 0; i < 8; i++) rnd();
    for (int i = 0; i < ARENA; i += 8) {
        uint64_t v = rnd() % 3 ? pointer() : 0;
        if (rnd() % 3 == 0) { float f[2]; f[0] = small(); f[1] = small(); memcpy(&v, f, 8); }
        if (rnd() % 8 == 0) v = rnd() % 64;
        memcpy(start_mem + i, &v, 8);
    }
    CPU c = {0};
    uint64_t* g = &c.rax;
    for (int i = 0; i < 16; i++) g[i] = rnd() % 4 ? pointer() : rnd() % 32;
    for (int i = 0; i < 16; i++) for (int j = 0; j < 4; j++) c.xmm[i].f32[j] = small();
    c.rsp = (uint64_t)(uintptr_t)arena + STACK - 8;
    c.mxcsr = 0x1f80;
    return c;
}

static double now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1e9 + (double)t.tv_nsec; }
__attribute__((noinline)) static void nothing(CPU* c) { __asm__ volatile("" :: "r"(c) : "memory"); }
#ifdef __x86_64__
static uint64_t timed_va;
__attribute__((noinline)) static void original(CPU* c) { run_native(c, timed_va); }
#endif
// Nanoseconds a call, from the same state each time (what it changed is put back between calls): the best of five rounds, each 100 calls
// or 0.1 ms (in tens).
static double timed(void (*volatile f)(CPU*), const CPU* begin, const Change* changes, int count) {
    double best = 1e18;
    for (int round = 0; round < 5; round++) {
        const double t = now_ns();
        int calls = 0;
        while (calls < 100 && (calls % 10 || now_ns() - t < 1e5)) {
            calls++;
            CPU c = *begin;
            f(&c);
            for (int j = 0; j < count; j++) if (changes[j].at != STACK - 8) memcpy(arena + changes[j].at, start_mem + changes[j].at, 8);
        }
        const double ns = (now_ns() - t) / calls;
        if (ns < best) best = ns;
    }
    return best;
}

static int by_size(const void* a, const void* b) { return (*(const double*)a > *(const double*)b) - (*(const double*)a < *(const double*)b); }

int main(int argc, char** argv) {
    if (argc < 3 || offsetof(CPU, xmm) != 184) return fprintf(stderr, "harness <binary> <runs>, or CPU's layout moved: %zu\n", offsetof(CPU, xmm)), 2;
    const int fd = open(argv[1], O_RDONLY), runs = atoi(argv[2]);
    for (int i = 0; i < segment_count; i++) {
        const Segment s = segments[i];
        const uint64_t lo = s.va & ~4095ull, hi = (s.va + s.memsz + 4095) & ~4095ull;
        void* at = mmap((void*)(uintptr_t)lo, hi - lo, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
        if (at != (void*)(uintptr_t)lo || pread(fd, (void*)(uintptr_t)s.va, s.filesz, (off_t)s.off) != (ssize_t)s.filesz) return perror("map"), 1;
        mprotect(at, hi - lo, PROT_READ | (!REPLAY && s.flags & 1 ? PROT_EXEC : 0));
    }
    // Nothing mapped for 64 MB either side: a function writing past it faults, and does not reach the C library's data.
    const size_t guard = 64 << 20;
    void* const wanted = (void*)(uintptr_t)0x2000000000ull; // (the same on every machine: pointers are part of the states)
    uint8_t* around = mmap(wanted, guard * 2 + ARENA, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED_NOREPLACE, -1, 0);
    if (around != wanted || mprotect(around + guard, ARENA, PROT_READ | PROT_WRITE)) return perror("arena"), 1;
    arena = around + guard;
    stack_t alt = {.ss_sp = malloc(1 << 16), .ss_size = 1 << 16};
    sigaltstack(&alt, NULL);
    struct sigaction a = {.sa_sigaction = on_signal, .sa_flags = SA_ONSTACK | SA_NODEFER | SA_SIGINFO};
    const int caught[] = {SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGTRAP, SIGPROF, SIGABRT};
    for (int i = 0; i < 7; i++) sigaction(caught[i], &a, NULL);

    // The record: where the originals returned to, then each run that ran: its case and number, its registers, and each
    // eight bytes of memory it changed.
    FILE* record = argc > 3 ? fopen(argv[3], REPLAY ? "rb" : "wb") : NULL;
    if (REPLAY && !record) return fprintf(stderr, "a record is needed here\n"), 2;
    uint64_t back = 0;
#ifdef __x86_64__
    back = (uint64_t)(uintptr_t)native_return;
    if (record) fwrite(&back, 8, 1, record);
#else
    if (fread(&back, 8, 1, record) != 1) return 2;
#endif
    static Change changes[ARENA / 8];
    Run run = {0};
    int more = REPLAY ? fread(&run, sizeof run, 1, record) == 1 : 0;
    int same = 0, differ = 0, never = 0, nan_only = 0, rough = 0;
    long compared = 0;
    double* const plain_ratio = calloc((size_t)case_count + 1, 8), *const local_ratio = calloc((size_t)case_count + 1, 8);
    int ratios = 0, loose = 0;
    double original_ns = 0, lifted_ns = 0, local_ns = 0;
    for (int k = 0; k < case_count; k++) {
        int good = 0, bad = 0, nans = 0;
        for (int r = 0; r < runs && !bad; r++) {
            if (REPLAY && (!more || run.which != k || run.run != r)) continue; // (did not run there)
            CPU begin = make_state(cases[k].va, r), n = begin;
            int count = 0;
#ifdef __x86_64__
            memcpy(arena, start_mem, ARENA);
            const int ns = sigsetjmp(escape, 1);
            if (!ns) { watchdog(20); run_native(&n, cases[k].va); }
            watchdog(0);
            settle();
            if (ns) continue; // the original does not run from this state
            memcpy(native_mem, arena, ARENA);
            const double expected_ns = 0;
            for (int i = 0; i < ARENA; i += 8) if (memcmp(native_mem + i, start_mem + i, 8)) { changes[count].at = i; memcpy(&changes[count++].value, native_mem + i, 8); }
#else
            count = run.changes;
            const double expected_ns = run.original_ps / 1000.0;
            memcpy(&n.rax, run.g, sizeof run.g);
            memcpy(n.xmm, run.x, sizeof run.x);
            if (count > ARENA / 8 || fread(changes, sizeof(Change), (size_t)count, record) != (size_t)count) return fprintf(stderr, "the record ends early\n"), 2;
            more = fread(&run, sizeof run, 1, record) == 1;
            memcpy(native_mem, start_mem, ARENA);
            for (int i = 0; i < count; i++) memcpy(native_mem + changes[i].at, &changes[i].value, 8);
#endif
            void (*const ways[2])(CPU*) = {cases[k].lifted, cases[k].local};
            for (int way = 0; way < 2 && !bad; way++) {
                CPU l = begin;
                guest_x87_control = 0x37F;
                memcpy(arena, start_mem, ARENA);
                memcpy(arena + STACK - 8, &back, 8); // what the call pushed
                const int ls = sigsetjmp(escape, 1);
                if (!ls) { watchdog(2000); ways[way](&l); }
                watchdog(0);
                const char* what = NULL;
                int which = 0;
            again:
                if (ls) { what = "signal"; which = ls; }
                for (int i = 0; i < 16 && !what; i++) if ((&n.rax)[i] != (&l.rax)[i] && !(way && scratch(i))) { what = "register"; which = i; }
                for (int i = 0; i < (way ? 2 : 16) && !what; i++) if (!alike(n.xmm[i].u8, l.xmm[i].u8, 16, &nans)) { what = "xmm"; which = i; }
                for (int i = 0; i < ARENA && !what; i += 8) if (!(way && i >= STACK - DEAD && i < STACK) && !alike(native_mem + i, arena + i, 8, &nans)) { what = "memory"; which = i; }
                // A bool's register: the bits over its byte are whatever was there, at times the caller's own.
                if (what && way && what[0] == 'r' && which == 0 && (n.rax & 255) == (l.rax & 255) && (n.rax & 255) < 2) {
                    l.rax = n.rax;
                    loose++;
                    what = NULL;
                    goto again;
                }
                if (!what) continue;
                bad = 1;
                if (cases[k].rough) break;
                printf("DIFFER %#lx run %d (%s): %s %d\n", (unsigned long)cases[k].va, r, way ? "local" : "plain", what, which);
                if (what[0] == 'r') printf("  original %#lx lifted %#lx\n", (unsigned long)(&n.rax)[which], (unsigned long)(&l.rax)[which]);
                if (what[0] == 'm') printf("  stack%+d original %016lx lifted %016lx before %016lx\n", which - (STACK - 8), (unsigned long)rd64((uint64_t)(uintptr_t)native_mem + which), (unsigned long)rd64((uint64_t)(uintptr_t)arena + which), (unsigned long)rd64((uint64_t)(uintptr_t)start_mem + which));
                for (int i = 0; i < 16 && !ls; i++)
                    if (memcmp(&n.xmm[i], &l.xmm[i], 16))
                        printf("  xmm%d original %08x %08x %08x %08x lifted %08x %08x %08x %08x\n", i, n.xmm[i].u32[0], n.xmm[i].u32[1],
                               n.xmm[i].u32[2], n.xmm[i].u32[3], l.xmm[i].u32[0], l.xmm[i].u32[1], l.xmm[i].u32[2], l.xmm[i].u32[3]);
            }
            if (bad) continue;
            int original_ps = 0;
            if (!good) { // timed from the first state it runs from
                memcpy(arena, start_mem, ARENA);
                memcpy(arena + STACK - 8, &back, 8);
                const double none = timed(nothing, &begin, changes, count);
                const double plain = timed(cases[k].lifted, &begin, changes, count) - none, local = timed(cases[k].local, &begin, changes, count) - none;
                double its = expected_ns; // (replaying: from the record)
#ifdef __x86_64__
                timed_va = (uint64_t)(uintptr_t)just_return;
                const double call = timed(original, &begin, changes, count);
                timed_va = cases[k].va;
                its = timed(original, &begin, changes, count) - call;
                original_ps = its > 0 && its < 2e6 ? (int)(its * 1000) : 0;
                settle();
#endif
                if (getenv("TIMES")) printf("TIME %#lx %.1f %.1f %.1f\n", (unsigned long)cases[k].va, its, plain, local);
                original_ns += its, lifted_ns += plain, local_ns += local;
                if (its > 5) plain_ratio[ratios] = plain / its, local_ratio[ratios++] = local / its;
            }
#ifdef __x86_64__
            if (record) {
                Run w = {k, r, count, original_ps, {0}, {{0}}};
                memcpy(w.g, &n.rax, sizeof w.g);
                memcpy(w.x, n.xmm, sizeof w.x);
                fwrite(&w, sizeof w, 1, record);
                fwrite(changes, sizeof(Change), (size_t)count, record);
            }
#endif
            good++; compared++;
        }
        while (REPLAY && more && run.which == k) { // (a function given up on: past the rest of its runs)
            fseek(record, (long)sizeof(Change) * run.changes, SEEK_CUR);
            more = fread(&run, sizeof run, 1, record) == 1;
        }
        if (bad && cases[k].rough) rough++; else if (bad) differ++; else if (good) { same++; nan_only += nans; } else never++;
    }
    if (REPLAY && more) return fprintf(stderr, "the record was not read to its end\n"), 2;
    if (record) fclose(record);
    printf("functions %d: same %d (%d but for which NaN), differ %d, differ with a rough reciprocal %d, never ran from a random state %d; %ld runs compared (%d but for the bits over a bool)\n", case_count, same, nan_only, differ, rough, never, compared, loose);
    printf("one call of each, us: original (on the PC) %.2f, lifted %.2f, with local registers %.2f\n", original_ns / 1e3, lifted_ns / 1e3, local_ns / 1e3);
    qsort(plain_ratio, (size_t)ratios, sizeof(double), by_size);
    qsort(local_ratio, (size_t)ratios, sizeof(double), by_size);
    if (ratios) printf("times the original, %d functions of 5 ns or more: lifted %.2f (middle), with local registers %.2f, a tenth over %.2f\n", ratios, plain_ratio[ratios / 2], local_ratio[ratios / 2], local_ratio[ratios * 9 / 10]);
    return differ != 0;
}
