// The game's own memory, as lifted code reads and writes it, over pcrecomp's cpu64.h. x86 keeps one thread's writes in order for
// every other thread, and its reads too; ARM promises neither. There each whole-number read is an acquire and each write a
// release (a cheap form on ARMv8.4), which also orders the vector and float ones around them. The compiler may not keep a
// value over a loop either: that loop may be waiting for another thread.
// rs and ws: a function's own stack, and what is never written (tools/recomp/lift.py says which): plain.
#pragma once
#define rd8 plain_rd8
#define rd16 plain_rd16
#define rd32 plain_rd32
#define rd64 plain_rd64
#define wr8 plain_wr8
#define wr16 plain_wr16
#define wr32 plain_wr32
#define wr64 plain_wr64
#include "cpu64.h"
#undef rd8
#undef rd16
#undef rd32
#undef rd64
#undef wr8
#undef wr16
#undef wr32
#undef wr64
#ifndef MEMORY_READ
#ifdef __x86_64__
#define MEMORY_READ __ATOMIC_RELAXED // (x86's own order is the rest)
#define MEMORY_WRITE __ATOMIC_RELAXED
#else
#define MEMORY_READ __ATOMIC_ACQUIRE
#define MEMORY_WRITE __ATOMIC_RELEASE
#endif
#endif
#define MEMORY(n) \
    static inline __attribute__((always_inline)) uint##n##_t rs##n(uint64_t a) { return plain_rd##n(a); } \
    static inline __attribute__((always_inline)) void ws##n(uint64_t a, uint##n##_t v) { plain_wr##n(a, v); } \
    static inline __attribute__((always_inline)) uint##n##_t rd##n(uint64_t a) { return MEMORY_READ < 0 ? plain_rd##n(a) : __atomic_load_n((uint##n##_t*)(uintptr_t)a, MEMORY_READ); } \
    static inline __attribute__((always_inline)) void wr##n(uint64_t a, uint##n##_t v) { if (MEMORY_WRITE < 0) plain_wr##n(a, v); else __atomic_store_n((uint##n##_t*)(uintptr_t)a, v, MEMORY_WRITE); }
MEMORY(8) MEMORY(16) MEMORY(32) MEMORY(64)
#undef MEMORY

void guest_pause(void); // x86's pause: a turn of a loop that waits for another thread
