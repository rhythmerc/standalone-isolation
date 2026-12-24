// MMX, which only libvpx's hand-written code uses here, and three SSE ones it has. The registers are each function's own
// (mm64[8]): none of its functions leaves something in one for another.
#pragma once
#include <stdint.h>
#include <string.h>
#define MMX_FN static inline __attribute__((always_inline))
typedef union { uint64_t q; uint32_t u32[2]; int32_t i32[2]; uint16_t u16[4]; int16_t i16[4]; uint8_t u8[8]; int8_t i8[8]; } MM;
MMX_FN int mm_clamp(int v, int low, int high) { return v < low ? low : v > high ? high : v; }
MMX_FN uint64_t mm_load(uint64_t at, int bytes) { uint64_t v = 0; memcpy(&v, (const void*)(uintptr_t)at, bytes); return v; }
MMX_FN void mm_store(uint64_t at, uint64_t v, int bytes) { memcpy((void*)(uintptr_t)at, &v, bytes); }
#define LANES(name, count, field, expression) MMX_FN uint64_t mmx_##name(uint64_t _d, uint64_t _s) { \
    const MM d = {_d}, s = {_s}; MM r = {0}; for (int i = 0; i < count; i++) r.field[i] = expression; return r.q; }
LANES(paddb, 8, u8, d.u8[i] + s.u8[i]) LANES(paddw, 4, u16, d.u16[i] + s.u16[i]) LANES(paddd, 2, u32, d.u32[i] + s.u32[i])
LANES(psubb, 8, u8, d.u8[i] - s.u8[i]) LANES(psubw, 4, u16, d.u16[i] - s.u16[i]) LANES(psubd, 2, u32, d.u32[i] - s.u32[i])
LANES(paddsb, 8, i8, mm_clamp(d.i8[i] + s.i8[i], -128, 127)) LANES(psubsb, 8, i8, mm_clamp(d.i8[i] - s.i8[i], -128, 127))
LANES(paddsw, 4, i16, mm_clamp(d.i16[i] + s.i16[i], -32768, 32767)) LANES(psubsw, 4, i16, mm_clamp(d.i16[i] - s.i16[i], -32768, 32767))
LANES(paddusb, 8, u8, mm_clamp(d.u8[i] + s.u8[i], 0, 255)) LANES(psubusb, 8, u8, mm_clamp(d.u8[i] - s.u8[i], 0, 255))
LANES(paddusw, 4, u16, mm_clamp(d.u16[i] + s.u16[i], 0, 65535)) LANES(psubusw, 4, u16, mm_clamp(d.u16[i] - s.u16[i], 0, 65535))
LANES(pmullw, 4, i16, d.i16[i] * s.i16[i]) LANES(pmulhw, 4, i16, (d.i16[i] * s.i16[i]) >> 16)
LANES(pmaddwd, 2, u32, (uint32_t)(d.i16[2 * i] * s.i16[2 * i]) + (uint32_t)(d.i16[2 * i + 1] * s.i16[2 * i + 1]))
LANES(pmaddubsw, 4, i16, mm_clamp(d.u8[2 * i] * s.i8[2 * i] + d.u8[2 * i + 1] * s.i8[2 * i + 1], -32768, 32767))
LANES(pavgb, 8, u8, (d.u8[i] + s.u8[i] + 1) >> 1)
LANES(pcmpeqb, 8, u8, d.u8[i] == s.u8[i] ? 255 : 0) LANES(pcmpeqw, 4, u16, d.u16[i] == s.u16[i] ? 65535 : 0)
LANES(pcmpgtb, 8, u8, d.i8[i] > s.i8[i] ? 255 : 0) LANES(pcmpgtw, 4, u16, d.i16[i] > s.i16[i] ? 65535 : 0)
LANES(punpcklbw, 8, u8, i & 1 ? s.u8[i / 2] : d.u8[i / 2]) LANES(punpckhbw, 8, u8, i & 1 ? s.u8[4 + i / 2] : d.u8[4 + i / 2])
LANES(punpcklwd, 4, u16, i & 1 ? s.u16[i / 2] : d.u16[i / 2]) LANES(punpckhwd, 4, u16, i & 1 ? s.u16[2 + i / 2] : d.u16[2 + i / 2])
LANES(punpckldq, 2, u32, i ? s.u32[0] : d.u32[0]) LANES(punpckhdq, 2, u32, i ? s.u32[1] : d.u32[1])
LANES(packsswb, 8, i8, mm_clamp(i < 4 ? d.i16[i] : s.i16[i - 4], -128, 127)) LANES(packuswb, 8, u8, mm_clamp(i < 4 ? d.i16[i] : s.i16[i - 4], 0, 255))
LANES(packssdw, 4, i16, mm_clamp(i < 2 ? d.i32[i] : s.i32[i - 2], -32768, 32767))
LANES(pshufb, 8, u8, s.u8[i] & 0x80 ? 0 : d.u8[s.u8[i] & 7])
LANES(psllw, 4, u16, _s > 15 ? 0 : d.u16[i] << _s) LANES(psrlw, 4, u16, _s > 15 ? 0 : d.u16[i] >> _s) LANES(psraw, 4, i16, d.i16[i] >> (_s > 15 ? 15 : _s))
LANES(pslld, 2, u32, _s > 31 ? 0 : d.u32[i] << _s) LANES(psrld, 2, u32, _s > 31 ? 0 : d.u32[i] >> _s) LANES(psrad, 2, i32, d.i32[i] >> (_s > 31 ? 31 : _s))
#undef LANES
MMX_FN uint64_t mmx_psllq(uint64_t d, uint64_t s) { return s > 63 ? 0 : d << s; }
MMX_FN uint64_t mmx_psrlq(uint64_t d, uint64_t s) { return s > 63 ? 0 : d >> s; }
MMX_FN uint64_t mmx_por(uint64_t d, uint64_t s) { return d | s; }
MMX_FN uint64_t mmx_pand(uint64_t d, uint64_t s) { return d & s; }
MMX_FN uint64_t mmx_pandn(uint64_t d, uint64_t s) { return ~d & s; }
MMX_FN uint64_t mmx_pxor(uint64_t d, uint64_t s) { return d ^ s; }
MMX_FN uint64_t mmx_psadbw(uint64_t _d, uint64_t _s) {
    const MM d = {_d}, s = {_s};
    int sum = 0;
    for (int i = 0; i < 8; i++) sum += d.u8[i] > s.u8[i] ? d.u8[i] - s.u8[i] : s.u8[i] - d.u8[i];
    return (uint64_t)sum;
}
MMX_FN uint64_t mmx_pshufw(uint64_t _s, int how) {
    const MM s = {_s};
    MM r;
    for (int i = 0; i < 4; i++) r.u16[i] = s.u16[how >> (2 * i) & 3];
    return r.q;
}
MMX_FN XMM sse_psadbw(XMM d, XMM s) { d.u64[0] = mmx_psadbw(d.u64[0], s.u64[0]), d.u64[1] = mmx_psadbw(d.u64[1], s.u64[1]); return d; }
MMX_FN XMM sse_palignr(XMM d, XMM s, int by) {
    uint8_t both[64] = {0};
    memcpy(both, &s, 16), memcpy(both + 16, &d, 16);
    memcpy(&d, both + (by > 32 ? 32 : by), 16);
    return d;
}
MMX_FN XMM sse_mpsadbw(XMM d, XMM s, int how) {
    XMM r;
    for (int i = 0; i < 8; i++) {
        int sum = 0;
        for (int j = 0; j < 4; j++) { const int v = d.u8[(how & 4) + i + j] - s.u8[(how & 3) * 4 + j]; sum += v < 0 ? -v : v; }
        r.u16[i] = (uint16_t)sum;
    }
    return r;
}
