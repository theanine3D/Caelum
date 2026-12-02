/* math2 - more of the MSL C library's fdlibm math: atan, atan2, acos (and their public wrappers), floor, ceil,
 * 2026-11-22. Same rules as math1 (sys/..._math1_trig.c): fdlibm's C with CodeWarrior's fused multiply-adds as the
 * core's ppc_fma, constants and tables read from the game, the stack words and r3 left as the original leaves them.
 *
 *   0x8034BE90 atan            0x80349820 __ieee754_atan2   0x8034CA58 atan2 (wrapper)
 *   0x80349510 __ieee754_acos  0x8034CA38 acos (wrapper)    0x8034C2D0 floor              0x8034C090 ceil
 * atan2 runs ~780 000 times in a two-minute battle (camera and facing angles), atan ~840 000.
 */
#include "port.h"

enum { FN_ATAN = SDK_atan, FN_ATAN2 = SDK___ieee754_atan2, FN_ACOS = 0x80349510u };
static const u32 ATAN_TAB = G_ATAN_TAB;    /* fdlibm s_atan: atanhi[4] +0, atanlo[4] +32, aT[11] +64 */
static const u32 F_SQRT_NAN = G_F_SQRT_NAN;  /* the float CodeWarrior's inline sqrt returns for x < 0 */
static const u32 F_SQRT_EQ = G_F_SQRT_EQ;   /* ... and for the (unreachable) second "x == 0" test */

static inline u64 d_bits(f64 d) { union { f64 d; u64 u; } x = { d }; return x.u; }
static inline f64 d_from(u64 u) { union { u64 u; f64 d; } x = { u }; return x.d; }
static inline u32 hi_word(f64 d) { return (u32)(d_bits(d) >> 32); }
static inline u32 lo_word(f64 d) { return (u32)d_bits(d); }
static inline f64 lfd_at(CPUState* ctx, u32 a) { return d_from(((u64)mem_read32(ctx, a) << 32) | mem_read32(ctx, a + 4)); }
static inline void stfd_at(CPUState* ctx, u32 a, f64 v) {
    const u64 u = d_bits(v);
    mem_write32(ctx, a, (u32)(u >> 32));
    mem_write32(ctx, a + 4, (u32)u);
}
static inline f64 lfs_at(CPUState* ctx, u32 a) { union { u32 u; f32 f; } x = { mem_read32(ctx, a) }; return (f64)x.f; }
static inline f64 K(CPUState* ctx, u32 neg_off) { return lfd_at(ctx, GUEST_R2 - neg_off); }

/* Offsets below GUEST_R2 of the f64 constant pool this file reads (value in the comment). */
enum {
    C_ONE = 9520,           /* f64 1.0 */
    C_HUGE_1E300_A = 9528,  /* f64 1e300: "huge" for the inexact trigger */
    C_TWO = 9512,           /* f64 2.0 */
    C_ONE_HALF = 9504,      /* f64 1.5 */
    C_MINUS_ONE = 9496,     /* f64 -1.0 */
    C_PI = 10352,            /* f64 pi */
    C_MINUS_PI = 10344,      /* f64 -pi */
    C_MINUS_PI_2 = 10336,    /* f64 -pi/2 */
    C_PI_2 = 10328,          /* f64 pi/2 */
    C_PI_4 = 10320,          /* f64 pi/4 */
    C_MINUS_PI_4 = 10312,    /* f64 -pi/4 */
    C_3PI_4 = 10304,         /* f64 3pi/4 */
    C_MINUS_3PI_4 = 10296,   /* f64 -3pi/4 */
    C_ZERO_A = 10288,        /* f64 +0.0 */
    C_MINUS_ZERO = 10280,    /* f64 -0.0 */
    C_PI_LO = 10272,         /* f64 1.2246e-16: low part of pi */
    C_ZERO_B = 10496,        /* f64 0.0 */
    C_PI_B = 10488,          /* f64 pi */
    C_PIO2_HI = 10480,       /* f64 pi/2 */
    C_PIO2_LO = 10472,       /* f64 6.1232e-17: low part of pi/2 */
    C_PS0 = 10464,           /* acos pS0 */
    C_PS1 = 10456,           /* acos pS1 */
    C_PS2 = 10448,           /* acos pS2 */
    C_PS3 = 10440,           /* acos pS3 */
    C_PS4 = 10432,           /* acos pS4 */
    C_PS5 = 10424,           /* acos pS5 */
    C_ONE_B = 10416,         /* f64 1.0 */
    C_QS1 = 10408,           /* acos qS1 */
    C_QS2 = 10400,           /* acos qS2 */
    C_QS3 = 10392,           /* acos qS3 */
    C_QS4 = 10384,           /* acos qS4 */
    C_HALF = 10376,          /* f64 0.5 */
    C_THREE = 10368,         /* f64 3.0 */
    C_TWO_B = 10360,         /* f64 2.0 */
    C_HUGE_CEIL = 9488,     /* f64 1e300 */
    C_ZERO_CEIL = 9480,     /* f64 0.0 */
    C_HUGE_FLOOR = 9464,    /* f64 1e300 */
    C_ZERO_FLOOR = 9456,    /* f64 0.0 */
};
/* Stack slots (sp + offset) of the original functions. */
enum {
    ATAN_STK_X = 8,           /* atan, acos, floor/ceil: the argument stored as a double */
    ATAN2_STK_Y = 8, ATAN2_STK_X = 16, ATAN2_STK_Z = 24, ATAN2_STK_SAVED_R31 = 44,
    ACOS_STK_S = 16,          /* s (sqrt) stored; low word at +4 cleared to get df */
    ACOS_STK_S_LO = 20,
    FLOOR_STK_I0 = 8, FLOOR_STK_I1 = 12
};
static inline f64 fmadd(CPUState* ctx, f64 a, f64 c, f64 b) { f64 r = 0; ppc_fma(ctx, a, c, b, false, false, false, &r); return r; }
static inline f64 fmsub(CPUState* ctx, f64 a, f64 c, f64 b) { f64 r = 0; ppc_fma(ctx, a, c, b, false, true, false, &r); return r; }
static inline f64 fnmsub(CPUState* ctx, f64 a, f64 c, f64 b) { f64 r = 0; ppc_fma(ctx, a, c, b, false, true, true, &r); return r; }
static inline f64 fneg(f64 x) { return d_from(d_bits(x) ^ 0x8000000000000000ull); }
static inline f64 fabs_(f64 x) { return d_from(d_bits(x) & 0x7FFFFFFFFFFFFFFFull); }
static inline f64 frsqrte(CPUState* ctx, f64 x) { f64 r = 0; ppc_frsqrte(ctx, x, &r); return r; }

/** atan(x) - fdlibm s_atan.c: |x| >= 2^66 -> +-pi/2 (NaN passes through); |x| < 0.4375 -> the series directly;
 * otherwise x is mapped into [-0.4375, 0.4375] by one of four identities (id 0..3: atan(1/2), atan(1),
 * atan(3/2), atan(inf)) and atan(x) = atanhi[id] - ((x (s1+s2) - atanlo[id]) - x). r3 is left at the table
 * base's high half, 0x40040000, or the table entry, as the original's code paths leave it. Original 0x8034BE90
 * (leaf, 16-byte frame). */
void port_atan(CPUState* ctx)
{
    f64 x = ctx->fpr[1];
    const u32 sp = ctx->gpr[1] - 16;
    mem_write32(ctx, sp, ctx->gpr[1]);
    ctx->gpr[3] = 0x80430000u;
    stfd_at(ctx, sp + ATAN_STK_X, x);
    const u32 hx = hi_word(x), ix = hx & 0x7FFFFFFFu;
    const f64 one = K(ctx, C_ONE);
    s32 id;
    if (ix >= 0x44100000u) {                                 /* |x| >= 2^66 */
        if (ix > 0x7FF00000u || (ix == 0x7FF00000u && lo_word(x) != 0)) { ctx->fpr[1] = x + x; return; }   /* NaN */
        const f64 hi3 = lfd_at(ctx, ATAN_TAB + 24), lo3 = lfd_at(ctx, ATAN_TAB + 56);
        ctx->fpr[1] = (s32)hx > 0 ? hi3 + lo3 : fneg(hi3) - lo3;
        return;
    }
    if (ix < 0x3FDC0000u) {                                  /* |x| < 0.4375 */
        if (ix < 0x3E200000u) {                              /* |x| < 2^-29: atan(x) = x (raising inexact) */
            const f64 t = K(ctx, C_HUGE_1E300_A) + x;                  /* huge + x */
            if (t > one) return;                             /* f1 is still x */
        }
        id = -1;
    } else {
        x = fabs_(x);
        stfd_at(ctx, sp + ATAN_STK_X, x);
        if (ix < 0x3FF30000u) {                              /* |x| < 1.1875 */
            if (ix < 0x3FE60000u) {                          /* 7/16 <= |x| < 11/16: atan(1/2) */
                const f64 two = K(ctx, C_TWO);
                id = 0;
                stfd_at(ctx, sp + ATAN_STK_X, fmsub(ctx, two, x, one) / (two + x));
            } else {                                         /* 11/16 <= |x| < 19/16: atan(1) */
                id = 1;
                stfd_at(ctx, sp + ATAN_STK_X, (x - one) / (one + x));
            }
        } else {
            ctx->gpr[3] = 0x40040000u;
            if (ix < 0x40038000u) {                          /* |x| < 2.4375: atan(3/2) */
                const f64 onehalf = K(ctx, C_ONE_HALF);
                id = 2;
                stfd_at(ctx, sp + ATAN_STK_X, (x - onehalf) / fmadd(ctx, onehalf, x, one));
            } else {                                         /* 2.4375 <= |x| < 2^66: atan(inf) */
                id = 3;
                stfd_at(ctx, sp + ATAN_STK_X, K(ctx, C_MINUS_ONE) / x);     /* -1/x */
            }
        }
    }
    x = lfd_at(ctx, sp + ATAN_STK_X);
    f64 aT[11];
    for (u32 i = 0; i < 11; i++) aT[i] = lfd_at(ctx, ATAN_TAB + 64 + 8 * i);
    const f64 z = x * x, w = z * z;
    /* odd terms aT0 + w (aT2 + ... aT10), even terms aT1 + w (aT3 + ... aT9) - fdlibm's s1 / s2 split */
    const f64 o = fmadd(ctx, w, fmadd(ctx, w, fmadd(ctx, w, fmadd(ctx, w, fmadd(ctx, w, aT[10], aT[8]), aT[6]), aT[4]), aT[2]), aT[0]);
    const f64 e = fmadd(ctx, w, fmadd(ctx, w, fmadd(ctx, w, fmadd(ctx, w, aT[9], aT[7]), aT[5]), aT[3]), aT[1]);
    const f64 s2 = w * e, s1 = z * o;
    if (id < 0) {
        ctx->fpr[1] = fnmsub(ctx, x, s1 + s2, x);            /* x - x (s1 + s2) */
        return;
    }
    const u32 ent = ATAN_TAB + 8u * (u32)id;
    ctx->gpr[3] = ent;
    const f64 r = s1 + s2;
    const f64 lo = lfd_at(ctx, ent + 32), hi = lfd_at(ctx, ent);
    const f64 res = hi - (fmsub(ctx, x, r, lo) - x);
    ctx->fpr[1] = (s32)hx < 0 ? fneg(res) : res;
}

/** __ieee754_atan2(y, x) - fdlibm e_atan2.c: NaN in -> x + y; x == 1 -> atan(y); the zero / infinity cases by
 * the quadrant m = 2 (x < 0) + (y < 0); otherwise z = atan(|y/x|) (or +-pi/2 / 0 when the exponents differ by more
 * than 60) placed in its quadrant with pi = pi_hi + pi_lo. r31 holds m across the atan call (the original's
 * callee-saved use); r3 is 0x7FF00000 unless atan ran. Original 0x80349820 (48-byte frame). */
void port_ieee754_atan2(CPUState* ctx)
{
    const f64 y = ctx->fpr[1], x = ctx->fpr[2];
    const u32 lr0 = ctx->lr, s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 48);
    ctx->gpr[3] = 0x7FF00000u;
    stfd_at(ctx, sp + ATAN2_STK_X, x);
    stfd_at(ctx, sp + ATAN2_STK_Y, y);
    mem_write32(ctx, sp + ATAN2_STK_SAVED_R31, s31);
    const u32 hx = hi_word(x), lx = lo_word(x), ix = hx & 0x7FFFFFFFu;
    const u32 hy = hi_word(y), ly = lo_word(y), iy = hy & 0x7FFFFFFFu;
    f64 r;
    if ((ix | ((lx | (0u - lx)) >> 31)) > 0x7FF00000u || (iy | ((ly | (0u - ly)) >> 31)) > 0x7FF00000u) {
        r = x + y;                                           /* x or y is NaN */
        goto out;
    }
    if (((hx - 0x3FF00000u) | lx) == 0) {                    /* x == 1.0: atan(y) */
        ctx->fpr[1] = y;
        guest_call(ctx, FN_ATAN, ctx->gpr[3]);
        ctx->lr = SDK___ieee754_atan2 + 0x84;
        r = ctx->fpr[1];
        goto out;
    }
    const u32 m = ((hx >> 30) & 2u) | (hy >> 31);
    ctx->gpr[31] = m;
    const f64 pi = K(ctx, C_PI), npi = K(ctx, C_MINUS_PI);
    if ((iy | ly) == 0) {                                    /* y == 0 */
        if (m <= 1) { r = y; goto out; }                     /* atan(+-0, +anything) = +-0 */
        r = m == 2 ? pi : npi;                               /* atan(+-0, -anything) = +-pi */
        goto out;
    }
    if ((ix | lx) == 0) { r = (s32)hy < 0 ? K(ctx, C_MINUS_PI_2) : K(ctx, C_PI_2); goto out; }   /* x == 0: -+pi/2 */
    if (ix == 0x7FF00000u) {                                 /* x is +-INF */
        if (iy == 0x7FF00000u) {
            static const u32 both_inf[4] = { C_PI_4, C_MINUS_PI_4, C_3PI_4, C_MINUS_3PI_4 };   /* pi/4, -pi/4, 3pi/4, -3pi/4 */
            r = K(ctx, both_inf[m]);
        } else {
            static const u32 x_inf[4] = { C_ZERO_A, C_MINUS_ZERO, C_PI, C_MINUS_PI };      /* +0, -0, +pi, -pi */
            r = K(ctx, x_inf[m]);
        }
        goto out;
    }
    if (iy == 0x7FF00000u) { r = (s32)hy < 0 ? K(ctx, C_MINUS_PI_2) : K(ctx, C_PI_2); goto out; }   /* y is +-INF */
    {
        const s32 k = ((s32)iy - (s32)ix) >> 20;
        f64 z;
        if (k > 60) {                                        /* |y/x| > 2^60 */
            z = K(ctx, C_PI_2);
            stfd_at(ctx, sp + ATAN2_STK_Z, z);
        } else if ((s32)hx < 0 && k < -60) {                 /* |y|/x < -2^60 */
            z = K(ctx, C_ZERO_A);
            stfd_at(ctx, sp + ATAN2_STK_Z, z);
        } else {
            ctx->fpr[1] = fabs_(y / x);
            guest_call(ctx, FN_ATAN, ctx->gpr[3]);
            ctx->lr = SDK___ieee754_atan2 + 0x20C;
            z = ctx->fpr[1];
            stfd_at(ctx, sp + ATAN2_STK_Z, z);
        }
        const f64 pi_lo = K(ctx, C_PI_LO);
        if (m == 0) r = lfd_at(ctx, sp + ATAN2_STK_Z);
        else if (m == 1) {                                   /* -z: flip the sign bit of the stored high word */
            mem_write32(ctx, sp + ATAN2_STK_Z, mem_read32(ctx, sp + ATAN2_STK_Z) ^ 0x80000000u);
            r = lfd_at(ctx, sp + ATAN2_STK_Z);
        } else if (m == 2) r = pi - (lfd_at(ctx, sp + ATAN2_STK_Z) - pi_lo);
        else r = (lfd_at(ctx, sp + ATAN2_STK_Z) - pi_lo) - pi;
    }
out:
    ctx->fpr[1] = r;
    ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 48);
}

/* CodeWarrior's inline sqrt as acos uses it: x > 0 -> x * (1/sqrt x by frsqrte + four Newton steps
 * g = half g (three - x g^2)); x == 0 -> zero; otherwise the floats at 0x8057BC20 / 0x8057BC24 (both compares are
 * kept as written). */
static f64 sqrt_inline(CPUState* ctx, f64 x, f64 half, f64 three, f64 zero)
{
    if (x > zero) {
        f64 g = frsqrte(ctx, x), t;
        for (int i = 0; i < 4; i++) {
            t = g * g;
            g = half * g;
            t = fnmsub(ctx, x, t, three);
            g = g * t;
        }
        return x * g;
    }
    if (zero == x) return zero;
    if (x == zero) return lfs_at(ctx, F_SQRT_EQ);
    return lfs_at(ctx, F_SQRT_NAN);
}

/** __ieee754_acos(x) - fdlibm e_acos.c: |x| >= 1 -> 0 / pi / NaN; |x| < 0.5 -> pi/2 - (x - (pio2_lo - x r(x^2)));
 * x < -0.5 -> pi - 2 (s + (r s - pio2_lo)), s = sqrt((1+x)/2); x > 0.5 -> 2 (df + (r s + c)), s = sqrt((1-x)/2),
 * df = s with its low word cleared, c = (z - df^2) / (s + df). r(z) = p(z)/q(z) with fdlibm's pS0..pS5, qS1..qS4.
 * Original 0x80349510 (leaf, 32-byte frame). */
void port_ieee754_acos(CPUState* ctx)
{
    const f64 x = ctx->fpr[1];
    const u32 sp = ctx->gpr[1] - 32;
    mem_write32(ctx, sp, ctx->gpr[1]);
    stfd_at(ctx, sp + ATAN_STK_X, x);
    const u32 hx = hi_word(x), ix = hx & 0x7FFFFFFFu;
    ctx->gpr[3] = ix;
    if (ix >= 0x3FF00000u) {                                 /* |x| >= 1 */
        ctx->gpr[3] = ix - 0x3FF00000u;
        if ((ctx->gpr[3] | lo_word(x)) == 0) { ctx->fpr[1] = (s32)hx > 0 ? K(ctx, C_ZERO_B) : K(ctx, C_PI_B); return; }
        ctx->gpr[3] = 0x80580000u;
        ctx->fpr[1] = lfs_at(ctx, F_SQRT_NAN);              /* acos(|x| > 1) is NaN */
        return;
    }
    const f64 pS0 = K(ctx, C_PS0), pS1 = K(ctx, C_PS1), pS2 = K(ctx, C_PS2), pS3 = K(ctx, C_PS3), pS4 = K(ctx, C_PS4),
              pS5 = K(ctx, C_PS5), qS1 = K(ctx, C_QS1), qS2 = K(ctx, C_QS2), qS3 = K(ctx, C_QS3), qS4 = K(ctx, C_QS4),
              one = K(ctx, C_ONE_B), pio2_lo = K(ctx, C_PIO2_LO), pio2_hi = K(ctx, C_PIO2_HI), half = K(ctx, C_HALF),
              three = K(ctx, C_THREE), two = K(ctx, C_TWO_B), zero = K(ctx, C_ZERO_B), pi = K(ctx, C_PI_B);
    if (ix < 0x3FE00000u) {                                  /* |x| < 0.5 */
        if (ix <= 0x3C600000u) { ctx->fpr[1] = pio2_hi; return; }   /* |x| < 2^-57 */
        const f64 z = x * x;
        const f64 p = z * fmadd(ctx, z, fmadd(ctx, z, fmadd(ctx, z, fmadd(ctx, z, fmadd(ctx, pS5, z, pS4), pS3), pS2), pS1), pS0);
        const f64 q = fmadd(ctx, z, fmadd(ctx, z, fmadd(ctx, z, fmadd(ctx, qS4, z, qS3), qS2), qS1), one);
        ctx->fpr[1] = pio2_hi - (x - fnmsub(ctx, x, p / q, pio2_lo));
        return;
    }
    if ((s32)hx < 0) {                                       /* x < -0.5 */
        const f64 z = half * (one + x);
        const f64 q = fmadd(ctx, z, fmadd(ctx, z, fmadd(ctx, z, fmadd(ctx, qS4, z, qS3), qS2), qS1), one);
        const f64 p = z * fmadd(ctx, z, fmadd(ctx, z, fmadd(ctx, z, fmadd(ctx, z, fmadd(ctx, pS5, z, pS4), pS3), pS2), pS1), pS0);
        const f64 s = sqrt_inline(ctx, z, half, three, zero);
        const f64 w = fmsub(ctx, p / q, s, pio2_lo);         /* r s - pio2_lo */
        ctx->fpr[1] = fnmsub(ctx, two, s + w, pi);           /* pi - 2 (s + w) */
        return;
    }
    {                                                        /* x > 0.5 */
        const f64 z = half * (one - x);
        const f64 s = sqrt_inline(ctx, z, half, three, zero);
        stfd_at(ctx, sp + ACOS_STK_S, s);
        mem_write32(ctx, sp + ACOS_STK_S_LO, 0);
        const f64 df = lfd_at(ctx, sp + ACOS_STK_S);
        const f64 cnum = fnmsub(ctx, df, df, z);             /* z - df^2 */
        const f64 p = z * fmadd(ctx, z, fmadd(ctx, z, fmadd(ctx, z, fmadd(ctx, z, fmadd(ctx, pS5, z, pS4), pS3), pS2), pS1), pS0);
        const f64 q = fmadd(ctx, z, fmadd(ctx, z, fmadd(ctx, z, fmadd(ctx, qS4, z, qS3), qS2), qS1), one);
        const f64 c = cnum / (s + df);
        ctx->fpr[1] = two * (df + fmadd(ctx, p / q, s, c));
    }
}

/* floor / ceil: fdlibm's bit-level versions. j0 = the unbiased exponent; the fraction bits below the binary point are
 * cleared, rounding the integer part away from zero (floor: negatives, ceil: positives) when any were set; the
 * "huge + x > 0" test is fdlibm's inexact trigger (it leaves its sum in f1 until the result is reloaded). r3 is left
 * as the original's paths leave it. Originals 0x8034C2D0 / 0x8034C090 (leaf, 16-byte frame). */
static void floor_ceil(CPUState* ctx, bool is_ceil)
{
    const f64 x = ctx->fpr[1];
    const u32 sp = ctx->gpr[1] - 16;
    mem_write32(ctx, sp, ctx->gpr[1]);
    stfd_at(ctx, sp + FLOOR_STK_I0, x);
    u32 i0 = mem_read32(ctx, sp + FLOOR_STK_I0), i1 = mem_read32(ctx, sp + FLOOR_STK_I1);
    ctx->gpr[3] = (i0 >> 20) & 0x7FFu;
    const s32 j0 = (s32)ctx->gpr[3] - 1023;
    const f64 huge = K(ctx, is_ceil ? 9488 : 9464), zero = K(ctx, is_ceil ? 9480 : 9456);
    /* round away from zero for negatives (floor) / positives (ceil) */
    #define ROUNDS_UP(i0) (is_ceil ? (s32)(i0) > 0 : (s32)(i0) < 0)
    if (j0 < 20) {
        if (j0 < 0) {                                        /* |x| < 1 */
            ctx->fpr[1] = huge + x;
            if (ctx->fpr[1] > zero) {
                if (!is_ceil) {
                    if ((s32)i0 >= 0) { i0 = 0; i1 = 0; }
                    else if (((i0 & 0x7FFFFFFFu) | i1) != 0) { i0 = 0xBFF00000u; i1 = 0; }    /* -1 */
                } else {
                    if ((s32)i0 < 0) { i0 = 0x80000000u; i1 = 0; }                        /* -0 */
                    else if ((i0 | i1) != 0) { i0 = 0x3FF00000u; i1 = 0; }                /* 1 */
                }
            }
        } else {
            ctx->gpr[3] = 0x00100000u;
            const u32 i = (u32)((s32)0x000FFFFF >> j0);
            if (((i0 & i) | i1) == 0) { ctx->fpr[1] = x; return; }   /* already integral */
            ctx->fpr[1] = huge + x;
            if (ctx->fpr[1] > zero) {
                if (ROUNDS_UP(i0)) i0 += (u32)((s32)0x00100000 >> j0);
                i0 &= ~i;
                i1 = 0;
            }
        }
    } else if (j0 > 51) {
        ctx->fpr[1] = j0 == 0x400 ? x + x : x;               /* inf or NaN / already integral */
        return;
    } else {
        ctx->gpr[3] = 0xFFFFFFFFu;
        const u32 i = 0xFFFFFFFFu >> (j0 - 20);
        if ((i1 & i) == 0) { ctx->fpr[1] = x; return; }      /* already integral */
        ctx->fpr[1] = huge + x;
        if (ctx->fpr[1] > zero) {
            if (ROUNDS_UP(i0)) {
                if (j0 == 20) i0 += 1;
                else {
                    ctx->gpr[3] = 1;
                    const u32 j = i1 + (1u << (52 - j0));
                    if (j < i1) i0 += 1;                     /* carry */
                    i1 = j;
                }
            }
            i1 &= ~i;
        }
    }
    #undef ROUNDS_UP
    mem_write32(ctx, sp + FLOOR_STK_I0, i0);
    mem_write32(ctx, sp + FLOOR_STK_I1, i1);
    ctx->fpr[1] = lfd_at(ctx, sp + FLOOR_STK_I0);
}
/** floor(x). Original 0x8034C2D0. */
void port_floor(CPUState* ctx) { floor_ceil(ctx, false); }
/** ceil(x). Original 0x8034C090. */
void port_ceil(CPUState* ctx) { floor_ceil(ctx, true); }

/* the public wrappers: a 16-byte frame and the call (MSL builds without _LIB_VERSION error handling) */
static void wrap(CPUState* ctx, u32 fn, u32 ret)
{
    const u32 lr0 = ctx->lr;
    port_frame_enter(ctx, 16);
    guest_call(ctx, fn, ctx->gpr[3]);
    ctx->lr = ret;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 16);
}
/** acos(x) = __ieee754_acos(x). Original 0x8034CA38. */
void port_acos(CPUState* ctx) { wrap(ctx, FN_ACOS, 0x8034CA48u); }
/** atan2(y, x) = __ieee754_atan2(y, x). Original 0x8034CA58. */
void port_atan2(CPUState* ctx) { wrap(ctx, FN_ATAN2, 0x8034CA68u); }
