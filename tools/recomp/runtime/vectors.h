// SSE's operations on whole registers, as the compiler's vectors: one instruction on ARM too, where pcrecomp writes out each lane.
// Included after pcrecomp's cpu64.h. Which of two NaNs is kept may differ, as with single numbers.
#pragma once
#include <string.h>
typedef float VF __attribute__((vector_size(16)));
typedef double VD __attribute__((vector_size(16)));
typedef int32_t VI __attribute__((vector_size(16)));
typedef int64_t VL __attribute__((vector_size(16)));
typedef int16_t VS __attribute__((vector_size(16)));
typedef int8_t VB __attribute__((vector_size(16)));
typedef uint32_t VUI __attribute__((vector_size(16)));
typedef uint64_t VUL __attribute__((vector_size(16)));
typedef uint16_t VUS __attribute__((vector_size(16)));
typedef uint8_t VUB __attribute__((vector_size(16)));
#define VECTOR static __attribute__((always_inline)) inline
#define V_IN(T, name, from) T name; memcpy(&name, &from, 16)
#define V_OUT(value) XMM _r; memcpy(&_r, &_v, 16); return _r
#define V_TWO(name, T, R, expression) VECTOR XMM v_##name(XMM d, XMM s) { V_IN(T, a, d); V_IN(T, b, s); const R _v = (R)(expression); V_OUT(_v); }
#define V_ONE(name, T, R, expression) VECTOR XMM v_##name(XMM d, XMM s) { (void)d; V_IN(T, b, s); const R _v = (expression); V_OUT(_v); }

#define V_FLOATS(p, T, I) \
    V_TWO(add##p, T, T, a + b) V_TWO(sub##p, T, T, a - b) V_TWO(mul##p, T, T, a * b) V_TWO(div##p, T, T, a / b) \
    V_TWO(cmpeq##p, T, I, a == b) V_TWO(cmplt##p, T, I, a < b) V_TWO(cmple##p, T, I, a <= b) V_TWO(cmpunord##p, T, I, ~((a == a) & (b == b))) \
    V_TWO(cmpneq##p, T, I, ~(a == b)) V_TWO(cmpnlt##p, T, I, ~(a < b)) V_TWO(cmpnle##p, T, I, ~(a <= b)) V_TWO(cmpord##p, T, I, (a == a) & (b == b)) \
    V_TWO(min##p, T, I, ((I)a & (I)(a < b)) | ((I)b & ~(I)(a < b))) V_TWO(max##p, T, I, ((I)a & (I)(a > b)) | ((I)b & ~(I)(a > b))) \
    V_TWO(and##p, VL, VL, a & b) V_TWO(or##p, VL, VL, a | b) V_TWO(xor##p, VL, VL, a ^ b) V_TWO(andn##p, VL, VL, ~a & b)
V_FLOATS(ps, VF, VI)
V_FLOATS(pd, VD, VL)
V_TWO(pand, VL, VL, a & b) V_TWO(por, VL, VL, a | b) V_TWO(pxor, VL, VL, a ^ b) V_TWO(pandn, VL, VL, ~a & b)
V_TWO(paddb, VUB, VUB, a + b) V_TWO(paddw, VUS, VUS, a + b) V_TWO(paddd, VUI, VUI, a + b) V_TWO(paddq, VUL, VUL, a + b)
V_TWO(psubb, VUB, VUB, a - b) V_TWO(psubw, VUS, VUS, a - b) V_TWO(psubd, VUI, VUI, a - b) V_TWO(psubq, VUL, VUL, a - b)
V_TWO(pmullw, VUS, VUS, a * b)
V_TWO(pcmpeqb, VB, VB, a == b) V_TWO(pcmpeqw, VS, VS, a == b) V_TWO(pcmpeqd, VI, VI, a == b)
V_TWO(pcmpgtb, VB, VB, a > b) V_TWO(pcmpgtw, VS, VS, a > b) V_TWO(pcmpgtd, VI, VI, a > b)
V_ONE(cvtdq2ps, VI, VF, __builtin_convertvector(b, VF))

#define V_MIX(name, T, ...) V_TWO(name, T, T, __builtin_shufflevector(a, b, __VA_ARGS__))
V_MIX(unpcklps, VF, 0, 4, 1, 5) V_MIX(unpckhps, VF, 2, 6, 3, 7) V_MIX(unpcklpd, VD, 0, 2) V_MIX(unpckhpd, VD, 1, 3)
V_MIX(movlhps, VD, 0, 2) V_MIX(movhlps, VD, 3, 1)
V_MIX(punpckldq, VI, 0, 4, 1, 5) V_MIX(punpckhdq, VI, 2, 6, 3, 7) V_MIX(punpcklqdq, VL, 0, 2) V_MIX(punpckhqdq, VL, 1, 3)
V_MIX(punpcklwd, VS, 0, 8, 1, 9, 2, 10, 3, 11) V_MIX(punpckhwd, VS, 4, 12, 5, 13, 6, 14, 7, 15)
V_MIX(punpcklbw, VB, 0, 16, 1, 17, 2, 18, 3, 19, 4, 20, 5, 21, 6, 22, 7, 23) V_MIX(punpckhbw, VB, 8, 24, 9, 25, 10, 26, 11, 27, 12, 28, 13, 29, 14, 30, 15, 31)
// (which lanes: a constant in the instruction)
#define v_shufps(d, s, n) __extension__({ const XMM _x = (d), _y = (s); V_IN(VF, _a, _x); V_IN(VF, _b, _y); \
    const VF _v = __builtin_shufflevector(_a, _b, (n) & 3, (n) >> 2 & 3, ((n) >> 4 & 3) + 4, ((n) >> 6 & 3) + 4); XMM _z; memcpy(&_z, &_v, 16); _z; })
#define v_shufpd(d, s, n) __extension__({ const XMM _x = (d), _y = (s); V_IN(VD, _a, _x); V_IN(VD, _b, _y); \
    const VD _v = __builtin_shufflevector(_a, _b, (n) & 1, ((n) >> 1 & 1) + 2); XMM _z; memcpy(&_z, &_v, 16); _z; })
#define v_pshufd(d, s, n) __extension__({ const XMM _y = (s); V_IN(VI, _b, _y); \
    const VI _v = __builtin_shufflevector(_b, _b, (n) & 3, (n) >> 2 & 3, (n) >> 4 & 3, (n) >> 6 & 3); XMM _z; memcpy(&_z, &_v, 16); _z; })

#ifdef __aarch64__
#include <arm_neon.h>
V_ONE(sqrtps, VF, VF, (VF)vsqrtq_f32((float32x4_t)b)) V_ONE(sqrtpd, VD, VD, (VD)vsqrtq_f64((float64x2_t)b))
VECTOR uint32_t v_movmskps(XMM s) { V_IN(VUI, b, s); const VUI bits = (b >> 31) << (VUI){0, 1, 2, 3}; return vaddvq_u32((uint32x4_t)bits); }
VECTOR uint32_t v_movmskpd(XMM s) { return (uint32_t)(s.u64[0] >> 63 | s.u64[1] >> 63 << 1); }
#else
#include <emmintrin.h>
V_ONE(sqrtps, VF, VF, (VF)_mm_sqrt_ps((__m128)b)) V_ONE(sqrtpd, VD, VD, (VD)_mm_sqrt_pd((__m128d)b))
VECTOR uint32_t v_movmskps(XMM s) { V_IN(VF, b, s); return (uint32_t)_mm_movemask_ps((__m128)b); }
VECTOR uint32_t v_movmskpd(XMM s) { V_IN(VD, b, s); return (uint32_t)_mm_movemask_pd((__m128d)b); }
#endif
