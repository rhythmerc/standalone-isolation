// The x87 instructions the game has: 543, nearly all one inlined fmod. The stack is each function's own: nothing here
// passes a long double in a register. (A comparison's or a reciprocal's place in it would need more than this.)
#pragma once
#include <math.h>
#include <stdint.h>
#include <string.h>
typedef struct X87 { long double st[8]; unsigned top; uint16_t status; } X87;
extern __thread uint16_t guest_x87_control; // kept from call to call; only read back: remainders and copies do not round by it
#define X87_FN static inline __attribute__((always_inline))
#define ST(i) x->st[(x->top + (i)) & 7]
X87_FN void x87_push(X87* x, long double v) { x->top--; ST(0) = v; }
X87_FN void x87_pop(X87* x) { x->top++; }
X87_FN void x87_swap(X87* x, int i) { const long double v = ST(0); ST(0) = ST(i); ST(i) = v; }
// fprem may stop partway and say so (C2), to be run again; this one is always done at once, with the same end. C0, C3 and C1
// are the quotient's low bits.
X87_FN void x87_prem(X87* x) {
    const long double a = ST(0), b = ST(1), r = fmodl(a, b);
    unsigned q = 0;
    if (isfinite(a) && isfinite(b) && b != 0) q = (unsigned)fmodl(fabsl((a - r) / b), 8.0L); // (rough for a huge quotient)
    ST(0) = r;
    x->status = (uint16_t)((q & 4 ? 0x100 : 0) | (q & 2 ? 0x4000 : 0) | (q & 1 ? 0x200 : 0));
}
X87_FN uint16_t x87_status(const X87* x) { return (uint16_t)(x->status | (x->top & 7) << 11); }
// Ten bytes in memory. Where long double is another format they hold a double: only this code reads them back.
X87_FN long double x87_load80(uint64_t at) {
#ifdef __x86_64__
    long double v = 0;
    memcpy(&v, (const void*)(uintptr_t)at, 10);
#else
    double v;
    memcpy(&v, (const void*)(uintptr_t)at, 8);
#endif
    return v;
}
X87_FN void x87_store80(uint64_t at, long double v) {
#ifdef __x86_64__
    memcpy((void*)(uintptr_t)at, &v, 10);
#else
    const double d = (double)v;
    memcpy((void*)(uintptr_t)at, &d, 8), memset((char*)(uintptr_t)at + 8, 0, 2);
#endif
}
#undef ST
