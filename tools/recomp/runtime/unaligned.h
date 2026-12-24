// ARM's ordered reads and writes (memory.h) fault where they cross 16 bytes; x86's never do. For a SIGBUS handler: does what the
// instruction would have, with a barrier in place of its order, and goes on after it. False: it was something else.
#pragma once
#ifdef __aarch64__
#include <signal.h>
#include <stdint.h>
#include <string.h>
#include <ucontext.h>
static int finish_unaligned(const siginfo_t* info, void* context) {
    if (info->si_code != BUS_ADRALN) return 0;
    mcontext_t* const m = &((ucontext_t*)context)->uc_mcontext;
    const uint32_t is = *(const uint32_t*)(uintptr_t)m->pc, bytes = 1u << (is >> 30), n = is >> 5 & 31, t = is & 31;
    int64_t by = 0;
    int read, extend = 0; // (to 64 or 32 bits, with its sign)
    if ((is & 0x3FFFFC00) == 0x38BFC000 || (is & 0x3FFFFC00) == 0x08DFFC00) read = 1; // ldapr, ldar
    else if ((is & 0x3FFFFC00) == 0x089FFC00) read = 0; // stlr
    else if ((is & 0x3F200C00) == 0x19000000) { // stlur, ldapur, ldapurs
        const uint32_t kind = is >> 22 & 3;
        read = kind != 0, extend = kind == 2 ? 64 : kind == 3 ? 32 : 0;
        by = (int64_t)((uint64_t)(is >> 12 & 511) << 55) >> 55;
    } else return 0;
    void* const at = (void*)(uintptr_t)((n == 31 ? m->sp : m->regs[n]) + (uint64_t)by);
    uint64_t v = 0;
    if (read) {
        memcpy(&v, at, bytes);
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if (extend) v = (uint64_t)((int64_t)(v << (64 - 8 * bytes)) >> (64 - 8 * bytes));
        if (extend == 32) v = (uint32_t)v;
        if (t != 31) m->regs[t] = v;
    } else {
        if (t != 31) v = m->regs[t];
        __atomic_thread_fence(__ATOMIC_RELEASE);
        memcpy(at, &v, bytes);
    }
    m->pc += 4;
    return 1;
}
#endif
