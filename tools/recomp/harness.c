// Runs a function of the player's binary on the CPU and its lifted C from the same state, and compares registers and
// memory. The image's data is read only here: a function that writes a global faults both ways and is not counted.
#define _GNU_SOURCE
#include "cpu64.h"
#include <fcntl.h>
#include <setjmp.h>
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <sys/mman.h>
#include <sys/time.h>
#include <unistd.h>

typedef struct { uint64_t va; void (*lifted)(CPU*); } Case;
typedef struct { uint64_t va, filesz, memsz, off; int flags; } Segment;
extern const Case cases[];
extern const int case_count;
extern const Segment segments[];
extern const int segment_count;

int64_t g_image_delta = 0; // the image is mapped at its own address

enum { ARENA = 1 << 17, STACK = ARENA - 8192 };
static uint8_t *arena, start_mem[ARENA], native_mem[ARENA];
static sigjmp_buf escape;
static uint64_t host_rsp __attribute__((used)), target __attribute__((used)); // the assembly's
static void on_signal(int s) { siglongjmp(escape, s); }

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
);

static uint64_t seed = 88172645463325252ull;
static uint64_t rnd(void) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return seed; }
static uint64_t pointer(void) { return (uint64_t)(uintptr_t)arena + (rnd() % (ARENA / 2) & ~15ull); }
static float small(void) { return (float)((double)(int64_t)rnd() / 9.3e18 * 100); }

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

int main(int argc, char** argv) {
    if (argc < 3 || offsetof(CPU, xmm) != 184) return fprintf(stderr, "harness <binary> <runs>, or CPU's layout moved: %zu\n", offsetof(CPU, xmm)), 2;
    const int fd = open(argv[1], O_RDONLY), runs = atoi(argv[2]);
    for (int i = 0; i < segment_count; i++) {
        const Segment s = segments[i];
        const uint64_t lo = s.va & ~4095ull, hi = (s.va + s.memsz + 4095) & ~4095ull;
        void* at = mmap((void*)(uintptr_t)lo, hi - lo, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
        if (at != (void*)(uintptr_t)lo || pread(fd, (void*)(uintptr_t)s.va, s.filesz, (off_t)s.off) != (ssize_t)s.filesz) return perror("map"), 1;
        mprotect(at, hi - lo, PROT_READ | (s.flags & 1 ? PROT_EXEC : 0));
    }
    // Nothing mapped for 64 MB either side: a function writing past it faults, and does not reach the C library's data.
    const size_t guard = 64 << 20;
    uint8_t* around = mmap(NULL, guard * 2 + ARENA, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (around == MAP_FAILED || mprotect(around + guard, ARENA, PROT_READ | PROT_WRITE)) return perror("arena"), 1;
    arena = around + guard;
    stack_t alt = {.ss_sp = malloc(1 << 16), .ss_size = 1 << 16};
    sigaltstack(&alt, NULL);
    struct sigaction a = {.sa_handler = on_signal, .sa_flags = SA_ONSTACK | SA_NODEFER};
    const int caught[] = {SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGTRAP, SIGPROF, SIGABRT};
    for (int i = 0; i < 7; i++) sigaction(caught[i], &a, NULL);

    int same = 0, differ = 0, never = 0, nan_only = 0;
    long compared = 0;
    for (int k = 0; k < case_count; k++) {
        int good = 0, bad = 0, nans = 0;
        for (int r = 0; r < runs && !bad; r++) {
            for (int i = 0; i < ARENA; i += 8) {
                uint64_t v = rnd() % 3 ? pointer() : 0;
                if (rnd() % 3 == 0) { float f[2] = {small(), small()}; memcpy(&v, f, 8); }
                if (rnd() % 8 == 0) v = rnd() % 64;
                memcpy(start_mem + i, &v, 8);
            }
            CPU begin = {0};
            uint64_t* g = &begin.rax;
            for (int i = 0; i < 16; i++) g[i] = rnd() % 4 ? pointer() : rnd() % 32;
            for (int i = 0; i < 16; i++) for (int j = 0; j < 4; j++) begin.xmm[i].f32[j] = small();
            begin.rsp = (uint64_t)(uintptr_t)arena + STACK - 8;
            begin.mxcsr = 0x1f80;
            CPU n = begin, l = begin;
            memcpy(arena, start_mem, ARENA);
            const int ns = sigsetjmp(escape, 1);
            if (!ns) { watchdog(20); run_native(&n, cases[k].va); }
            watchdog(0);
            __asm__ volatile("cld");
            if (ns) continue; // the original does not run from this state
            memcpy(native_mem, arena, ARENA);
            memcpy(arena, start_mem, ARENA);
            { const uint64_t back = (uint64_t)(uintptr_t)native_return; memcpy(arena + STACK - 8, &back, 8); } // what the call pushed
            const int ls = sigsetjmp(escape, 1);
            if (!ls) { watchdog(2000); cases[k].lifted(&l); }
            watchdog(0);
            const char* what = NULL;
            int which = 0;
            if (ls) { what = "signal"; which = ls; }
            for (int i = 0; i < 16 && !what; i++) if ((&n.rax)[i] != (&l.rax)[i]) { what = "register"; which = i; }
            for (int i = 0; i < 16 && !what; i++) if (!alike(n.xmm[i].u8, l.xmm[i].u8, 16, &nans)) { what = "xmm"; which = i; }
            for (int i = 0; i < ARENA && !what; i += 8) if (!alike(native_mem + i, arena + i, 8, &nans)) { what = "memory"; which = i; }
            if (what) {
                bad = 1;
                printf("DIFFER %#lx run %d: %s %d\n", (unsigned long)cases[k].va, r, what, which);
                if (what[0] == 'r') printf("  original %#lx lifted %#lx\n", (unsigned long)(&n.rax)[which], (unsigned long)(&l.rax)[which]);
                if (what[0] == 'm') printf("  stack%+d original %016lx lifted %016lx before %016lx\n", which - (STACK - 8), *(uint64_t*)(native_mem + which), *(uint64_t*)(arena + which), *(uint64_t*)(start_mem + which));
                for (int i = 0; i < 16 && !ls; i++)
                    if (memcmp(&n.xmm[i], &l.xmm[i], 16))
                        printf("  xmm%d original %08x %08x %08x %08x lifted %08x %08x %08x %08x\n", i, n.xmm[i].u32[0], n.xmm[i].u32[1],
                               n.xmm[i].u32[2], n.xmm[i].u32[3], l.xmm[i].u32[0], l.xmm[i].u32[1], l.xmm[i].u32[2], l.xmm[i].u32[3]);
            }
            else { good++; compared++; }
        }
        if (bad) differ++; else if (good) { same++; nan_only += nans; } else never++;
    }
    printf("functions %d: same %d (%d but for which NaN), differ %d, never ran from a random state %d; %ld runs compared\n", case_count, same, nan_only, differ, never, compared);
    return differ != 0;
}
