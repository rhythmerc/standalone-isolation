// Runs lifted code in place of the original, on the PC: preloaded into the player's own game. The system's loader maps the
// binary, its libraries and its thread-local storage as ever; before the game's first instruction all of its code is made
// not executable. Whatever then goes there, from the entry point to a callback out of a library, faults, and is sent to the
// lifted function of that address. Calls out of lifted code to libraries run on the game's own stack, as they would have.
//
// Two stacks a thread: the game's (the thread's own; lifted code's rsp points into it), and one for the C functions.
#define _GNU_SOURCE
#include "guest.h"
#include "pc_own.h"
#include <cpuid.h>
#include <dlfcn.h>
#include <execinfo.h>
#include <pthread.h>
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <ucontext.h>
#include <unistd.h>
#include <xmmintrin.h>

extern const uint32_t guest_count, guest_at[];
extern void (*const guest_lifted[])(CPU*);
extern const uint64_t guest_text[2], guest_plt[2];

// ---- from an address to its lifted function: a bit for each address, and how many are set before each 64 ----
static uint64_t* bits;
static uint32_t* before;

static int find(uint64_t to) {
    const uint64_t at = to - guest_text[0];
    if (at >= guest_text[1] - guest_text[0]) return -1;
    const uint64_t word = bits[at / 64], bit = 1ull << (at % 64);
    return word & bit ? (int)(before[at / 64] + (uint32_t)__builtin_popcountll(word & (bit - 1))) : -1;
}

// ---- the machine's own code, called from lifted code: on the game's stack, where its arguments are ----
_Static_assert(offsetof(CPU, xmm) == 184 && offsetof(CPU, r8) == 64, "CPU's layout");
extern __thread uint64_t iso_c_sp __attribute__((tls_model("initial-exec"))); // where this thread's C stack is free
__thread uint64_t iso_c_sp, iso_entry __attribute__((tls_model("initial-exec")));
static __thread CPU* current;
__thread uint16_t guest_x87_control = 0x37F;
static __thread uint64_t last_calls[8]; // into libraries
static __thread unsigned last_call;

void iso_call_native(CPU* c, uint64_t to);
__asm__(
".text\n.type iso_call_native, @function\niso_call_native:\n"
" push %rbx\n push %rbp\n push %r12\n push %r13\n push %r14\n push %r15\n sub $8, %rsp\n"
" mov %rdi, %rbx\n mov %rsi, %r11\n"
" mov iso_c_sp@gottpoff(%rip), %r12\n mov %fs:(%r12), %r13\n mov %rsp, %fs:(%r12)\n mov %rsp, %rbp\n"
" movups 184(%rbx), %xmm0\n movups 200(%rbx), %xmm1\n movups 216(%rbx), %xmm2\n movups 232(%rbx), %xmm3\n"
" movups 248(%rbx), %xmm4\n movups 264(%rbx), %xmm5\n movups 280(%rbx), %xmm6\n movups 296(%rbx), %xmm7\n"
" mov 0(%rbx), %rax\n mov 8(%rbx), %rcx\n mov 16(%rbx), %rdx\n mov 48(%rbx), %rsi\n mov 56(%rbx), %rdi\n"
" mov 64(%rbx), %r8\n mov 72(%rbx), %r9\n mov 80(%rbx), %r10\n mov 32(%rbx), %rsp\n add $8, %rsp\n"
" call *%r11\n" // (its return address over the one the lifted code pushed)
" mov %rsp, 32(%rbx)\n mov %rbp, %rsp\n mov %r13, %fs:(%r12)\n"
" mov %rax, 0(%rbx)\n mov %rdx, 16(%rbx)\n movups %xmm0, 184(%rbx)\n movups %xmm1, 200(%rbx)\n"
" add $8, %rsp\n pop %r15\n pop %r14\n pop %r13\n pop %r12\n pop %rbp\n pop %rbx\n ret\n"
// ---- lifted code, entered from the machine's: the fault's handler goes on here, all registers as the call left them but r11 ----
".type iso_enter, @function\niso_enter:\n"
" mov iso_c_sp@gottpoff(%rip), %r11\n mov %fs:(%r11), %r11\n"
" lea -528(%r11), %r11\n and $-64, %r11\n"
" mov %rsp, 32(%r11)\n mov %rax, 0(%r11)\n mov %rcx, 8(%r11)\n mov %rdx, 16(%r11)\n mov %rbx, 24(%r11)\n mov %rbp, 40(%r11)\n"
" mov %rsi, 48(%r11)\n mov %rdi, 56(%r11)\n mov %r8, 64(%r11)\n mov %r9, 72(%r11)\n mov %r10, 80(%r11)\n"
" movups %xmm0, 184(%r11)\n movups %xmm1, 200(%r11)\n movups %xmm2, 216(%r11)\n movups %xmm3, 232(%r11)\n"
" movups %xmm4, 248(%r11)\n movups %xmm5, 264(%r11)\n movups %xmm6, 280(%r11)\n movups %xmm7, 296(%r11)\n"
" mov (%rsp), %rax\n mov %r11, %rsp\n push %rbx\n push %rax\n mov %r11, %rbx\n mov %r11, %rdi\n call iso_enter_c\n"
" mov 0(%rbx), %rax\n mov 16(%rbx), %rdx\n movups 184(%rbx), %xmm0\n movups 200(%rbx), %xmm1\n"
" mov 32(%rbx), %rcx\n mov (%rsp), %r11\n mov 8(%rsp), %rbx\n mov %rcx, %rsp\n jmp *%r11\n"
// (The return address as it was: a tail call to a library has put another in its place.)
);
void iso_enter(void);

static int verbose;
#define SAY(...) dprintf(2, "lifted: " __VA_ARGS__)

// The C functions under way, as places in this library (tools/recomp/names.py turns them into the game's addresses).
static void trail(void) {
    void* at[64];
    Dl_info me;
    dladdr((void*)trail, &me);
    for (unsigned i = 0; i < 8 && i < last_call; i++) {
        const uint64_t to = last_calls[(last_call - 1 - i) % 8];
        Dl_info d = {0};
        dladdr((void*)to, &d);
        dprintf(2, "%s %s", i ? "," : "last calls out:", d.dli_sname ? d.dli_sname : "?");
    }
    dprintf(2, "\n");
    const int n = backtrace(at, 64);
    dprintf(2, "trail:");
    for (int i = 0; i < n; i++) dprintf(2, " %#lx", (uint64_t)(uintptr_t)at[i] - (uint64_t)(uintptr_t)me.dli_fbase);
    dprintf(2, "\n");
}

__attribute__((noreturn)) static void stop(CPU* c, const char* what, uint64_t at) {
    SAY("%s at %#lx (thread %d; rsp %#lx, rdi %#lx, rsi %#lx, the return address %#lx)\n", what, at, (int)syscall(SYS_gettid), c->rsp, c->rdi, c->rsi, *(uint64_t*)c->rsp);
    trail();
    abort();
}
void guest_trap(CPU* c, uint64_t at, const char* what) { stop(c, what, at); }

// ---- what is ours before, after and in place of the game's functions (as in quest.c, for pc_own.c): where they are called through a pointer ----
static uint8_t* hooked; // for each function: which of these it has, and 1
static struct { void (*before)(void); void (*after)(void); int instead; } hooks[200];
static int hook_count;
static __thread const CPU* here; // the registers at the function around which ours is called
static void around(CPU* c, int k) {
    const int h = hooked[k] - 1;
    const CPU was = *c, *const outer = here;
    here = &was;
    if (hooks[h].before) hooks[h].before();
    here = outer;
    if (hooks[h].instead) c->rax = 0;
    else guest_lifted[k](c);
    here = &was;
    if (hooks[h].after) hooks[h].after();
    here = outer;
}
static int hook(uint64_t to, void (*before_it)(void), void (*after_it)(void), int instead) {
    const int k = find(to);
    if (k < 0 || hook_count == 200) return 0;
    if (!hooked) hooked = calloc(guest_count, 1);
    if (hooked[k]) return 0;
    hooks[hook_count].before = before_it, hooks[hook_count].after = after_it, hooks[hook_count].instead = instead;
    hooked[k] = (uint8_t)++hook_count;
    return 1;
}
int guest_around(uint64_t to, void (*before_it)(void), void (*after_it)(void)) { return hook(to, before_it, after_it, 0); }
uint64_t guest_first(void) { return here ? here->rdi : 0; }
int guest_instead(uint64_t to, void (*other)(void)) { return hook(to, other, NULL, 1); }
void dispatch(CPU* c, uint64_t to);
static float first_floats[2]; // what the next call has in its first two registers for them
void guest_floats(float a, float b) { first_floats[0] = a, first_floats[1] = b; }
uint64_t guest_call_with(uint64_t to, const uint64_t with[8]) { // from such a one of ours only, on the game's stack below what is in use
    if (!here) return 0;
    CPU c = *here;
    const CPU* const outer = here;
    c.rdi = with[0], c.rsi = with[1], c.rdx = with[2], c.rcx = with[3], c.r8 = with[4], c.r9 = with[5];
    c.rsp = (c.rsp - 256) & ~15ull;
    memcpy(&c.xmm[0], &first_floats[0], 4), memcpy(&c.xmm[1], &first_floats[1], 4), first_floats[0] = first_floats[1] = 0;
    uint64_t* const stack = (uint64_t*)(uintptr_t)(c.rsp -= 24);
    stack[0] = 0, stack[1] = with[6], stack[2] = with[7];
    dispatch(&c, to);
    here = outer;
    return c.rax;
}
uint64_t guest_call(uint64_t to, uint64_t a, uint64_t b, uint64_t c) { return guest_call_with(to, (const uint64_t[8]){a, b, c}); }

void dispatch(CPU* c, uint64_t to) {
    const int k = find(to);
    if (__builtin_expect(k >= 0, 1)) {
        if (__builtin_expect(!hooked || !hooked[k], 1)) guest_lifted[k](c);
        else around(c, k);
        return;
    }
    if (to >= guest_plt[0] && to < guest_plt[1]) { call_import(c, to + 6 + (int64_t)*(int32_t*)(to + 2)); return; }
    if (to - guest_text[0] < guest_text[1] - guest_text[0]) stop(c, "no function starts", to);
    if (to < 4096) stop(c, "a call to nothing", to);
    last_calls[last_call++ % 8] = to;
    if (__builtin_expect(verbose, 0)) {
        Dl_info d = {0};
        dladdr((void*)to, &d);
        SAY("out to %s, cpu %p, rsp %#lx, C's %#lx\n", d.dli_sname ? d.dli_sname : "?", (void*)c, c->rsp, iso_c_sp);
    }
    iso_call_native(c, to);
}
void call_import(CPU* c, uint64_t slot) { dispatch(c, *(uint64_t*)slot); }

__attribute__((used)) void iso_enter_c(CPU* c) {
    CPU* const outer = current;
    const uint64_t c_sp = iso_c_sp;
    current = c;
    c->mxcsr = _mm_getcsr();
    if (__builtin_expect(verbose, 0)) SAY("in to %#lx, cpu %p, rsp %#lx, C's %#lx\n", iso_entry, (void*)c, c->rsp, iso_c_sp);
    dispatch(c, iso_entry);
    if (__builtin_expect(verbose, 0)) SAY("back out, cpu %p, rsp %#lx\n", (void*)c, c->rsp);
    current = outer;
    iso_c_sp = c_sp;
}

// ---- the system's instructions ----
void guest_pause(void) { __builtin_ia32_pause(); }
void guest_cpuid(CPU* c) {
    unsigned a = 0, b = 0, cx = 0, d = 0;
    __cpuid_count((unsigned)c->rax, (unsigned)c->rcx, a, b, cx, d);
    if ((unsigned)c->rax == 1) cx &= ~(1u << 28 | 1u << 27 | 1u << 26 | 1u << 12 | 1u << 25); // no AVX, XSAVE, FMA or AES: not lifted
    if ((unsigned)c->rax == 7) b = 0;
    c->rax = a, c->rbx = b, c->rcx = cx, c->rdx = d;
}
uint32_t guest_getcsr(void) { return _mm_getcsr(); }
void guest_mxcsr(CPU* c) { _mm_setcsr(c->mxcsr); }
void guest_syscall(CPU* c) {
    register uint64_t r10 __asm__("r10") = c->r10, r8 __asm__("r8") = c->r8, r9 __asm__("r9") = c->r9;
    uint64_t rax = c->rax;
    __asm__ volatile("syscall" : "+a"(rax) : "D"(c->rdi), "S"(c->rsi), "d"(c->rdx), "r"(r10), "r"(r8), "r"(r9) : "rcx", "r11", "memory");
    c->rax = rax;
}

// ---- setjmp and longjmp: a jump back into the C function the buffer was filled in ----
enum { JUMPS = 256 };
static __thread GuestJump* jumps;
static __thread CPU* jump_cpu[JUMPS];
static __thread uint64_t jump_c_sp[JUMPS];
GuestJump* guest_jump(CPU* c) {
    if (!jumps) jumps = calloc(JUMPS, sizeof *jumps);
    int k = 0;
    while (k < JUMPS && jumps[k].key && jumps[k].key != c->rdi) k++;
    if (k == JUMPS) stop(c, "too many setjmps", c->rdi);
    jumps[k].key = c->rdi, jump_cpu[k] = c, jump_c_sp[k] = iso_c_sp;
    return &jumps[k];
}
static int jump(uint64_t buffer, int value) {
    for (int k = 0; jumps && k < JUMPS && jumps[k].key; k++)
        if (jumps[k].key == buffer) {
            jump_cpu[k]->rax = (uint64_t)(value ? value : 1);
            iso_c_sp = jump_c_sp[k], current = jump_cpu[k];
            __builtin_longjmp(jumps[k].at, 1);
        }
    return 0; // (a library's own)
}

// What the game's imports find here before the C library (this library is preloaded).
static void go_back(const char* name, void* buffer, int value) {
    jump((uint64_t)(uintptr_t)buffer, value);
    ((void (*)(void*, int))dlsym(RTLD_NEXT, name))(buffer, value);
    abort();
}
__attribute__((visibility("default"))) void iso_longjmp(void*, int) __asm__("longjmp");
__attribute__((visibility("default"))) void iso_longjmp_chk(void*, int) __asm__("__longjmp_chk");
void iso_longjmp(void* buffer, int value) { go_back("longjmp", buffer, value); }
void iso_longjmp_chk(void* buffer, int value) { go_back("__longjmp_chk", buffer, value); }

// The game's own handler for faults would take ours away.
static int ours(int s) { return s == SIGSEGV; }
__attribute__((visibility("default"))) int sigaction(int s, const struct sigaction* now, struct sigaction* old) {
    static int (*real)(int, const struct sigaction*, struct sigaction*);
    if (!real) real = dlsym(RTLD_NEXT, "sigaction");
    if (ours(s) && now) { if (old) memset(old, 0, sizeof *old); return 0; }
    return real(s, now, old);
}
__attribute__((visibility("default"))) void (*signal(int s, void (*to)(int)))(int) {
    static void (*(*real)(int, void (*)(int)))(int);
    if (!real) real = dlsym(RTLD_NEXT, "signal");
    return ours(s) ? SIG_DFL : real(s, to);
}

// ---- the start ----
static void on_fault(int s, siginfo_t* info, void* context) {
    greg_t* const r = ((ucontext_t*)context)->uc_mcontext.gregs;
    const uint64_t to = (uint64_t)r[REG_RIP];
    if (to == (uint64_t)info->si_addr && to - guest_text[0] < guest_text[1] - guest_text[0]) {
        if (!iso_c_sp) { // a new thread
            const size_t size = 64 << 20;
            uint8_t* stack = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
            if (stack == MAP_FAILED) abort();
            mprotect(stack, 4096, PROT_NONE);
            iso_c_sp = (uint64_t)(uintptr_t)stack + size - 64;
        }
        iso_entry = to;
        r[REG_RIP] = (greg_t)(uintptr_t)iso_enter;
        return;
    }
    static __thread int again;
    if (again++) _exit(139);
    Dl_info where = {0};
    dladdr((void*)to, &where);
    SAY("signal %d at %#lx (%s+%#lx), address %p; thread %d; rax %#llx rdi %#llx rsi %#llx\n", s, to, where.dli_fname ? where.dli_fname : "?",
        to - (uint64_t)(uintptr_t)where.dli_fbase, info->si_addr, (int)syscall(SYS_gettid), r[REG_RAX], r[REG_RDI], r[REG_RSI]);
    trail();
    if (getenv("ISO_WAIT")) { SAY("waiting for a debugger\n"); for (;;) pause(); }
    struct sigaction none = {.sa_handler = SIG_DFL};
    syscall(SYS_rt_sigaction, s, &none, NULL, 8);
}

__attribute__((constructor)) static void start(void) {
    // Only in the game itself, not in what it starts.
    char name[256] = {0};
    if (readlink("/proc/self/exe", name, sizeof name - 1) < 0 || !strstr(name, "/AlienIsolation")) return;
    if (strcmp(strrchr(name, '/'), "/AlienIsolation")) return;
    verbose = getenv("ISO_VERBOSE") != NULL;
    const uint64_t span = guest_text[1] - guest_text[0], words = span / 64 + 1;
    bits = calloc(words, 8), before = calloc(words, 4);
    for (uint32_t i = 0; i < guest_count; i++) bits[(guest_at[i] - guest_text[0]) / 64] |= 1ull << ((guest_at[i] - guest_text[0]) % 64);
    for (uint64_t i = 1; i < words; i++) before[i] = before[i - 1] + (uint32_t)__builtin_popcountll(bits[i - 1]);
    int (*real)(int, const struct sigaction*, struct sigaction*) = dlsym(RTLD_NEXT, "sigaction");
    struct sigaction a = {.sa_sigaction = on_fault, .sa_flags = SA_SIGINFO | SA_NODEFER};
    real(SIGSEGV, &a, NULL);
    const uint64_t lo = guest_text[0] & ~4095ull, hi = (guest_text[1] + 4095) & ~4095ull;
    if (mprotect((void*)(uintptr_t)lo, hi - lo, PROT_READ)) { SAY("the code cannot be protected\n"); abort(); }
    // Not the stubs of its imports, on the pages that have nothing else: they only jump to the libraries. Where the program takes a
    // library function's address its stub is that function's address for every library, the graphics driver's hot loops too.
    const uint64_t stubs = (guest_plt[0] + 4095) & ~4095ull, after = guest_plt[1] & ~4095ull;
    if (after > stubs) mprotect((void*)(uintptr_t)stubs, after - stubs, PROT_READ | PROT_EXEC);
    SAY("%u functions in place of the original's\n", guest_count);
    pc_own_begin();
}
