// What lifted code runs on, beside pcrecomp's cpu64.h: calls to any address, thread-local storage, the system's instructions.
// Used by tools/recomp/lift_all.py's output and by its runtime.
#pragma once
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#define inline inline __attribute__((always_inline))
#include "cpu64.h"
#undef inline
#define g_image_delta 0
#include "x87.h"

void dispatch(CPU* c, uint64_t to);       // calls what is at an address: lifted, or the machine's own
void call_import(CPU* c, uint64_t slot);  // and what an import's slot holds
__attribute__((noreturn)) void guest_trap(CPU* c, uint64_t at, const char* what); // an instruction that is not translated
void guest_cpuid(CPU* c);
void guest_syscall(CPU* c);
uint32_t guest_getcsr(void);
void guest_mxcsr(CPU* c); // the rounding and denormals the game asked for
static __attribute__((always_inline)) inline void guest_rdtsc(CPU* c) {
#ifdef __x86_64__
    const uint64_t t = __builtin_ia32_rdtsc();
#else
    uint64_t t;
    __asm__ volatile("mrs %0, cntvct_el0" : "=r"(t));
#endif
    c->rax = (uint32_t)t, c->rdx = t >> 32;
}
static __attribute__((always_inline)) inline uint64_t guest_fs(void) {
#ifdef __x86_64__
    uint64_t v;
    __asm__("mov %%fs:0, %0" : "=r"(v));
    return v;
#else
    extern __thread uint64_t guest_thread;
    return guest_thread;
#endif
}
// setjmp's place in lifted code is the C function's own: the jump comes back into it with the registers as they were.
typedef struct GuestJump { uint64_t key; void* at[5]; CPU saved; } GuestJump;
GuestJump* guest_jump(CPU* c); // for the buffer in rdi
