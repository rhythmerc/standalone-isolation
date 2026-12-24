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
    if (is >> 26 == 5) return 1; // (another thread has settled it meanwhile, below: it is run again)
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

// A signal costs as much as thousands of instructions, and what faults once does so again: the instruction becomes a jump to the
// same access without its order, beside a barrier that gives it (as above). Those pieces are kept within reach of the code. The
// page of code is replaced by a copy of it that can be written: Android lets no page of a file be written and then run.
#include <sys/mman.h>
enum { PIECES = 1 << 18 }; // bytes
static uint32_t* unaligned_piece(uint64_t from) {
    static struct { uint32_t* at; uint32_t used; } areas[8];
    for (int i = 0; i < 8; i++) {
        if (!areas[i].at) {
            for (uint64_t far = 1 << 20; far < 100 << 20 && !areas[i].at; far += 1 << 20) // (after the code or before it)
                for (int before = 0; before < 2 && !areas[i].at; before++) {
                    void* const hint = (void*)(uintptr_t)((before ? from - far : from + far) & ~65535ull);
                    void* const got = mmap(hint, PIECES, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
                    if (got == hint) areas[i].at = got; else if (got != MAP_FAILED) munmap(got, PIECES);
                }
            if (!areas[i].at) return 0;
        }
        const int64_t by = (int64_t)((uint64_t)(uintptr_t)areas[i].at - from);
        if (by > -(120 << 20) && by < (120 << 20) && areas[i].used + 16 <= PIECES) { areas[i].used += 16; return areas[i].at + areas[i].used / 4 - 4; }
    }
    return 0;
}
static int settle_unaligned(uint64_t pc) {
    static int busy;
    if (__atomic_exchange_n(&busy, 1, __ATOMIC_ACQUIRE)) return 0; // (another thread is at it: next time)
    int done = 0;
    uint32_t* const code = (uint32_t*)(uintptr_t)pc;
    const uint32_t is = *code, low = is & 0xC00003FF; // its size and registers
    uint32_t plain = 0;
    int read = 1;
    if ((is & 0x3FFFFC00) == 0x38BFC000 || (is & 0x3FFFFC00) == 0x08DFFC00) plain = 0x39400000 | low;
    else if ((is & 0x3FFFFC00) == 0x089FFC00) plain = 0x39000000 | low, read = 0;
    else if ((is & 0x3F200C00) == 0x19000000) plain = is ^ 0x19000000 ^ 0x38000000, read = (is >> 22 & 3) != 0;
    uint32_t* const piece = plain ? unaligned_piece(pc) : 0;
    const uint64_t page = pc & ~4095ull;
    if (piece) {
        const int64_t back = (int64_t)(pc + 4 - (uint64_t)(uintptr_t)(piece + 2)), there = (int64_t)((uint64_t)(uintptr_t)piece - pc);
        piece[0] = read ? plain : 0xD5033BBF, piece[1] = read ? 0xD50339BF : plain; // dmb ish before a write, dmb ishld after a read
        piece[2] = 0x14000000 | ((uint32_t)(back / 4) & 0x3FFFFFF);
        __builtin___clear_cache((char*)piece, (char*)(piece + 4));
        void* const copy = mmap(0, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (copy != MAP_FAILED) {
            memcpy(copy, (const void*)(uintptr_t)page, 4096);
            *(uint32_t*)((uint8_t*)copy + (pc & 4095)) = 0x14000000 | ((uint32_t)(there / 4) & 0x3FFFFFF);
            __builtin___clear_cache((char*)copy, (char*)copy + 4096);
            done = !mprotect(copy, 4096, PROT_READ | PROT_EXEC) && mremap(copy, 4096, 4096, MREMAP_MAYMOVE | MREMAP_FIXED, (void*)(uintptr_t)page) != MAP_FAILED;
            if (!done) munmap(copy, 4096);
            else __builtin___clear_cache((char*)(uintptr_t)page, (char*)(uintptr_t)page + 4096);
        }
    }
    __atomic_store_n(&busy, 0, __ATOMIC_RELEASE);
    return done;
}
#endif
