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
static CPU* native_cpu __attribute__((used));
__asm__(
"run_native:\n push %rbx\n push %rbp\n push %r12\n push %r13\n push %r14\n push %r15\n"
" mov %rsp, host_rsp(%rip)\n mov %rdi, native_cpu(%rip)\n mov %rsi, target(%rip)\n mov %rdi, %rax\n"
" movups 192(%rax), %xmm0\n movups 208(%rax), %xmm1\n movups 224(%rax), %xmm2\n movups 240(%rax), %xmm3\n"
" movups 256(%rax), %xmm4\n movups 272(%rax), %xmm5\n movups 288(%rax), %xmm6\n movups 304(%rax), %xmm7\n"
" movups 320(%rax), %xmm8\n movups 336(%rax), %xmm9\n movups 352(%rax), %xmm10\n movups 368(%rax), %xmm11\n"
" movups 384(%rax), %xmm12\n movups 400(%rax), %xmm13\n movups 416(%rax), %xmm14\n movups 432(%rax), %xmm15\n"
" mov 8(%rax), %rcx\n mov 16(%rax), %rdx\n mov 24(%rax), %rbx\n mov 32(%rax), %rsp\n mov 40(%rax), %rbp\n"
" mov 48(%rax), %rsi\n mov 56(%rax), %rdi\n mov 64(%rax), %r8\n mov 72(%rax), %r9\n mov 80(%rax), %r10\n"
" mov 88(%rax), %r11\n mov 96(%rax), %r12\n mov 104(%rax), %r13\n mov 112(%rax), %r14\n mov 120(%rax), %r15\n"
" mov 0(%rax), %rax\n add $8, %rsp\n call *target(%rip)\n"
" push %rax\n mov native_cpu(%rip), %rax\n"
" mov %rcx, 8(%rax)\n mov %rdx, 16(%rax)\n mov %rbx, 24(%rax)\n mov %rbp, 40(%rax)\n mov %rsi, 48(%rax)\n"
" mov %rdi, 56(%rax)\n mov %r8, 64(%rax)\n mov %r9, 72(%rax)\n mov %r10, 80(%rax)\n mov %r11, 88(%rax)\n"
" mov %r12, 96(%rax)\n mov %r13, 104(%rax)\n mov %r14, 112(%rax)\n mov %r15, 120(%rax)\n"
" pop %rcx\n mov %rcx, 0(%rax)\n mov %rsp, 32(%rax)\n"
" movups %xmm0, 192(%rax)\n movups %xmm1, 208(%rax)\n movups %xmm2, 224(%rax)\n movups %xmm3, 240(%rax)\n"
" movups %xmm4, 256(%rax)\n movups %xmm5, 272(%rax)\n movups %xmm6, 288(%rax)\n movups %xmm7, 304(%rax)\n"
" movups %xmm8, 320(%rax)\n movups %xmm9, 336(%rax)\n movups %xmm10, 352(%rax)\n movups %xmm11, 368(%rax)\n"
" movups %xmm12, 384(%rax)\n movups %xmm13, 400(%rax)\n movups %xmm14, 416(%rax)\n movups %xmm15, 432(%rax)\n"
" mov host_rsp(%rip), %rsp\n pop %r15\n pop %r14\n pop %r13\n pop %r12\n pop %rbp\n pop %rbx\n ret\n"
);

static uint64_t seed = 88172645463325252ull;
static uint64_t rnd(void) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return seed; }
static uint64_t pointer(void) { return (uint64_t)(uintptr_t)arena + (rnd() % (ARENA / 2) & ~15ull); }
static float small(void) { return (float)((double)(int64_t)rnd() / 9.3e18 * 100); }

static void watchdog(int on) {
    struct itimerval t = {{0, 0}, {0, on ? 50000 : 0}};
    setitimer(ITIMER_REAL, &t, NULL);
}

int main(int argc, char** argv) {
    if (argc < 3 || offsetof(CPU, xmm) != 192) return fprintf(stderr, "harness <binary> <runs>, or CPU's layout moved: %zu\n", offsetof(CPU, xmm)), 2;
    const int fd = open(argv[1], O_RDONLY), runs = atoi(argv[2]);
    for (int i = 0; i < segment_count; i++) {
        const Segment s = segments[i];
        const uint64_t lo = s.va & ~4095ull, hi = (s.va + s.memsz + 4095) & ~4095ull;
        void* at = mmap((void*)(uintptr_t)lo, hi - lo, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
        if (at != (void*)(uintptr_t)lo || pread(fd, (void*)(uintptr_t)s.va, s.filesz, (off_t)s.off) != (ssize_t)s.filesz) return perror("map"), 1;
        mprotect(at, hi - lo, PROT_READ | (s.flags & 1 ? PROT_EXEC : 0));
    }
    arena = mmap(NULL, ARENA, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    stack_t alt = {.ss_sp = malloc(1 << 16), .ss_size = 1 << 16};
    sigaltstack(&alt, NULL);
    struct sigaction a = {.sa_handler = on_signal, .sa_flags = SA_ONSTACK | SA_NODEFER};
    const int caught[] = {SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGTRAP, SIGALRM, SIGABRT};
    for (int i = 0; i < 7; i++) sigaction(caught[i], &a, NULL);

    int same = 0, differ = 0, never = 0;
    long compared = 0;
    for (int k = 0; k < case_count; k++) {
        int good = 0, bad = 0;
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
            if (!ns) { watchdog(1); run_native(&n, cases[k].va); }
            watchdog(0);
            __asm__ volatile("cld");
            if (ns) continue; // the original does not run from this state
            memcpy(native_mem, arena, ARENA);
            memcpy(arena, start_mem, ARENA);
            memcpy(arena + STACK - 8, native_mem + STACK - 8, 8); // the return address the call pushed
            const int ls = sigsetjmp(escape, 1);
            if (!ls) { watchdog(1); cases[k].lifted(&l); }
            watchdog(0);
            const char* what = NULL;
            int which = 0;
            if (ls) { what = "signal"; which = ls; }
            for (int i = 0; i < 16 && !what; i++) if ((&n.rax)[i] != (&l.rax)[i]) { what = "register"; which = i; }
            for (int i = 0; i < 16 && !what; i++) if (memcmp(&n.xmm[i], &l.xmm[i], 16)) { what = "xmm"; which = i; }
            for (int i = 0; i < ARENA && !what; i++) if (arena[i] != native_mem[i]) { what = "memory"; which = i; }
            if (what) { bad = 1; printf("DIFFER %#lx run %d: %s %d\n", (unsigned long)cases[k].va, r, what, which); }
            else { good++; compared++; }
        }
        if (bad) differ++; else if (good) same++; else never++;
    }
    printf("functions %d: same %d, differ %d, never ran from a random state %d; %ld runs compared\n", case_count, same, differ, never, compared);
    return differ != 0;
}
