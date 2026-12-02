/* math3 - the MSL C library's log and pow (fdlibm e_log.c / e_pow.c) and their public wrappers, 2026-11-22.
 * Same rules as math1 / math2: fdlibm's C with CodeWarrior's fused multiply-adds as the core's ppc_fma, constants and
 * tables read from the game, the stack words, errno and r3 left as the original leaves them.
 *
 *   0x80349DEC __ieee754_log   0x8034CA98 log (wrapper)   0x8034A068 __ieee754_pow   0x8034CAB8 pow (wrapper)
 * pow calls scalbn (0x8034C4A4, still recompiled) for results near underflow.
 */
#include "port.h"

enum { FN_LOG = 0x80349DECu, FN_POW = 0x8034A068u, FN_SCALBN = 0x8034C4A4u };
static const u32 G_ZERO = 0x80581F20u - 13832u;   /* a global 0.0 (r13-relative) the library divides by */
static const u32 G_ERRNO = 0x80581F20u - 13848u;  /* errno; 33 = EDOM */
static const u32 POW_TAB = G_POW_TAB;           /* fdlibm e_pow: bp[2] +0, dp_h[2] +16, dp_l[2] +32 */
static const u32 F_NAN = G_F_SQRT_NAN;             /* the float NaN / sqrt-special values (see math2) */
static const u32 F_SQRT_EQ = G_F_SQRT_EQ;

/* Constant-pool offsets (GUEST_R2 - offset, read with K()): fdlibm's e_log.c / e_pow.c constants as f64. */
enum {
    K_NEG_TWO54 = 10264,   /* r2 - 10264: f64 -2^54: log(0) = -two54 / 0 */
    K_TWO54 = 10256,   /* r2 - 10256: f64 2^54 */
    K_ONE_LOG = 10248,   /* r2 - 10248: f64 1.0 */
    K_LN2_HI = 10240,   /* r2 - 10240: f64 ln2_hi 6.93147180369123816490e-01 */
    K_LN2_LO = 10232,   /* r2 - 10232: f64 ln2_lo 1.90821492927058770002e-10 */
    K_HALF_LOG = 10224,   /* r2 - 10224: f64 0.5 */
    K_THIRD_LOG = 10216,   /* r2 - 10216: f64 1/3 */
    K_TWO_LOG = 10208,   /* r2 - 10208: f64 2.0 */
    K_LG1 = 10200,   /* r2 - 10200: f64 Lg1 6.666666666666735130e-01 */
    K_LG3 = 10192,   /* r2 - 10192: f64 Lg3 2.857142874366239149e-01 */
    K_LG5 = 10184,   /* r2 - 10184: f64 Lg5 1.818357216161805012e-01 */
    K_LG7 = 10176,   /* r2 - 10176: f64 Lg7 1.479819860511658591e-01 */
    K_LG2_COEF = 10168,   /* r2 - 10168: f64 Lg2 3.999999999940941908e-01 */
    K_LG4 = 10160,   /* r2 - 10160: f64 Lg4 2.222219843214978396e-01 */
    K_LG6 = 10152,   /* r2 - 10152: f64 Lg6 1.531383769920937332e-01 */
    K_INT_MAGIC_LOG = 10144,   /* r2 - 10144: f64 2^52 + 2^31 */
    K_ONE_POW = 10136,   /* r2 - 10136: f64 1.0 */
    K_ZERO_POW = 10128,   /* r2 - 10128: f64 0.0 */
    K_HALF_POW = 10120,   /* r2 - 10120: f64 0.5 */
    K_THREE = 10112,   /* r2 - 10112: f64 3.0 */
    K_INF = 10104,   /* r2 - 10104: f64 +inf (the "huge2" overflow result) */
    K_THIRD_POW = 10096,   /* r2 - 10096: f64 1/3 */
    K_QUARTER = 10088,   /* r2 - 10088: f64 0.25 */
    K_IVLN2_H = 10080,   /* r2 - 10080: f64 ivln2_h 1.44269502162933349609e+00 */
    K_IVLN2_L = 10072,   /* r2 - 10072: f64 ivln2_l 1.92596299112661746887e-08 */
    K_IVLN2 = 10064,   /* r2 - 10064: f64 ivln2 1.44269504088896338700e+00 */
    K_TWO53 = 10056,   /* r2 - 10056: f64 2^53 */
    K_L1 = 10048,   /* r2 - 10048: f64 L1 5.99999999999994648725e-01 */
    K_L2 = 10040,   /* r2 - 10040: f64 L2 4.28571428578550184252e-01 */
    K_L3 = 10032,   /* r2 - 10032: f64 L3 3.33333329818377432918e-01 */
    K_L4 = 10024,   /* r2 - 10024: f64 L4 2.72728123808534006489e-01 */
    K_L5 = 10016,   /* r2 - 10016: f64 L5 2.30660745775561754067e-01 */
    K_L6 = 10008,   /* r2 - 10008: f64 L6 2.06975017800338417784e-01 */
    K_CP_H = 10000,   /* r2 - 10000: f64 cp_h 9.61796700954437255859e-01 */
    K_CP_L = 9992,   /* r2 - 9992: f64 cp_l -7.02846165095275826516e-09 */
    K_CP = 9984,   /* r2 - 9984: f64 cp 9.61796693925975554329e-01 */
    K_NEG_ONE = 9976,   /* r2 - 9976: f64 -1.0 */
    K_HUGE = 9968,   /* r2 - 9968: f64 1e300 */
    K_OVT = 9960,   /* r2 - 9960: f64 OVT 8.0085662595372944372e-17 */
    K_TINY = 9952,   /* r2 - 9952: f64 1e-300 */
    K_LG2_H = 9944,   /* r2 - 9944: f64 lg2_h 6.93147182464599609375e-01 */
    K_LN2_POW = 9936,   /* r2 - 9936: f64 lg2 6.93147180559945286227e-01 */
    K_LG2_L = 9928,   /* r2 - 9928: f64 lg2_l -1.90465429995776804525e-09 */
    K_P1 = 9920,   /* r2 - 9920: f64 P1 1.66666666666666019037e-01 */
    K_P2 = 9912,   /* r2 - 9912: f64 P2 -2.77777777770155933842e-03 */
    K_P3 = 9904,   /* r2 - 9904: f64 P3 6.61375632143793436117e-05 */
    K_P4 = 9896,   /* r2 - 9896: f64 P4 -1.65339022054652515390e-06 */
    K_P5 = 9888,   /* r2 - 9888: f64 P5 4.13813679705723846039e-08 */
    K_TWO_POW = 9880,   /* r2 - 9880: f64 2.0 */
    K_INT_MAGIC_POW = 9872,   /* r2 - 9872: f64 2^52 + 2^31 */
    GUEST_EDOM = 33,   /* errno value (EDOM in the game C library; a plain EDOM clashes with errno.h on Linux) */
};
/* Stack slots of port_ieee754_log (sp = its 32-byte frame; the argument x and the (double)k conversion words) */
enum { LOG_STK_X = 8, LOG_STK_DK_HI = 16, LOG_STK_DK_LO = 20 };
/* Stack slots of port_ieee754_pow (sp = its 144-byte frame): locals of e_pow.c and the saved f29-f31 */
enum {
    POW_STK_X = 8,
    POW_STK_Y = 16,
    POW_STK_TH = 24,
    POW_STK_SH = 32,
    POW_STK_TMP = 40,
    POW_STK_T1 = 48,
    POW_STK_Y1 = 56,
    POW_STK_PH = 64,
    POW_STK_AX = 72,
    POW_STK_Z = 80,
    POW_STK_N_DBL = 88,
    POW_STK_SAVE_F29 = 96,
    POW_STK_SAVE_F30 = 112,
    POW_STK_SAVE_F31 = 128,
};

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
static inline f64 fmadd(CPUState* ctx, f64 a, f64 c, f64 b) { f64 r = 0; ppc_fma(ctx, a, c, b, false, false, false, &r); return r; }
static inline f64 fmsub(CPUState* ctx, f64 a, f64 c, f64 b) { f64 r = 0; ppc_fma(ctx, a, c, b, false, true, false, &r); return r; }
static inline f64 fnmsub(CPUState* ctx, f64 a, f64 c, f64 b) { f64 r = 0; ppc_fma(ctx, a, c, b, false, true, true, &r); return r; }
static inline f64 fneg(f64 x) { return d_from(d_bits(x) ^ 0x8000000000000000ull); }
static inline f64 fabs_(f64 x) { return d_from(d_bits(x) & 0x7FFFFFFFFFFFFFFFull); }
static inline f64 frsqrte(CPUState* ctx, f64 x) { f64 r = 0; ppc_frsqrte(ctx, x, &r); return r; }
/* (double)n through the stack words at `at` (0x43300000, n ^ 0x80000000) minus 2^52 + 2^31 */
static inline f64 int_to_double(CPUState* ctx, u32 at, s32 n, f64 magic) {
    mem_write32(ctx, at + 4, (u32)n ^ 0x80000000u);
    mem_write32(ctx, at, 0x43300000u);
    return lfd_at(ctx, at) - magic;
}
/* store v at `at`, clear its low word, read it back: fdlibm's SET_LOW_WORD(v, 0) */
static inline f64 low_cleared(CPUState* ctx, u32 at, f64 v) {
    stfd_at(ctx, at, v);
    mem_write32(ctx, at + 4, 0);
    return lfd_at(ctx, at);
}

/** __ieee754_log(x) - fdlibm e_log.c: x = 2^k (1+f), sqrt(2)/2 < 1+f < sqrt(2); log(1+f) = f - s(f - R) with
 * s = f/(2+f) and R a degree-14 polynomial in s (Lg1..Lg7), or the shorter forms for |f| < 2^-20; result
 * k ln2_hi + (that + k ln2_lo). log(0) = -inf (-two54 / 0), log(x < 0) = NaN with errno = EDOM. Original
 * 0x80349DEC (leaf, 32-byte frame). */
void port_ieee754_log(CPUState* ctx)
{
    f64 x = ctx->fpr[1];
    const u32 sp = ctx->gpr[1] - 32;
    mem_write32(ctx, sp, ctx->gpr[1]);
    s32 k = 0;
    stfd_at(ctx, sp + LOG_STK_X, x);
    u32 hx = hi_word(x);
    const u32 lx = lo_word(x);
    ctx->gpr[3] = hx;
    if ((s32)hx < 0x00100000) {                              /* x < 2^-1022 */
        if (((hx & 0x7FFFFFFFu) | lx) == 0) { ctx->fpr[1] = K(ctx, K_NEG_TWO54) / lfd_at(ctx, G_ZERO); return; }  /* -two54/0 */
        if ((s32)hx < 0) {                                   /* log(-#) = NaN */
            const f64 d = x - x;
            mem_write32(ctx, G_ERRNO, GUEST_EDOM);
            ctx->fpr[1] = d / lfd_at(ctx, G_ZERO);
            return;
        }
        k = -54;                                             /* subnormal: scale up by 2^54 */
        x = x * K(ctx, K_TWO54);
        stfd_at(ctx, sp + LOG_STK_X, x);
        hx = mem_read32(ctx, sp + LOG_STK_X);
        ctx->gpr[3] = hx;
    }
    if ((s32)hx >= 0x7FF00000) { ctx->fpr[1] = lfd_at(ctx, sp + LOG_STK_X) + lfd_at(ctx, sp + LOG_STK_X); return; }   /* inf / NaN */
    const u32 m = hx & 0x000FFFFFu;
    const u32 ibits = m + 0x95F64u;
    k += ((s32)hx >> 20) - 1023;
    const u32 i = ibits & 0x00100000u;
    mem_write32(ctx, sp + LOG_STK_X, m | (i ^ 0x3FF00000u));        /* normalize x or x/2 */
    ctx->gpr[3] = (ibits >> 20) & 1u;
    k += (s32)ctx->gpr[3];
    x = lfd_at(ctx, sp + LOG_STK_X);
    const f64 f = x - K(ctx, K_ONE_LOG);                         /* f = x - 1 */
    const f64 ln2_hi = K(ctx, K_LN2_HI), ln2_lo = K(ctx, K_LN2_LO), magic = K(ctx, K_INT_MAGIC_LOG);
    if (((2u + m) & 0x000FFFFFu) < 3) {                      /* |f| < 2^-20 */
        const f64 zero = lfd_at(ctx, G_ZERO);
        if (f == zero) {
            if (k == 0) { ctx->fpr[1] = zero; return; }
            ctx->gpr[3] = (u32)k ^ 0x80000000u;
            const f64 dk = int_to_double(ctx, sp + LOG_STK_DK_HI, k, magic);
            ctx->fpr[1] = fmadd(ctx, ln2_hi, dk, ln2_lo * dk);
            return;
        }
        const f64 R = fnmsub(ctx, K(ctx, K_THIRD_LOG), f, K(ctx, K_HALF_LOG)) * (f * f);   /* f^2 (0.5 - f/3) */
        if (k == 0) { ctx->fpr[1] = f - R; return; }
        ctx->gpr[3] = (u32)k ^ 0x80000000u;
        const f64 dk = int_to_double(ctx, sp + LOG_STK_DK_HI, k, magic);
        ctx->fpr[1] = fmsub(ctx, ln2_hi, dk, fnmsub(ctx, ln2_lo, dk, R) - f);    /* dk ln2_hi - ((R - dk ln2_lo) - f) */
        return;
    }
    const f64 s = f / (K(ctx, K_TWO_LOG) + f);                   /* f / (2 + f) */
    ctx->gpr[3] = 0x00070000u;
    const s32 ii = (s32)(m - 0x6147Au), jj = (s32)(0x6B851u - m);
    const bool big = (ii | jj) > 0;
    const f64 Lg1 = K(ctx, K_LG1), Lg2 = K(ctx, K_LG2_COEF), Lg3 = K(ctx, K_LG3), Lg4 = K(ctx, K_LG4), Lg5 = K(ctx, K_LG5),
              Lg6 = K(ctx, K_LG6), Lg7 = K(ctx, K_LG7);
    const f64 z = s * s, w = z * z;
    mem_write32(ctx, sp + LOG_STK_DK_LO, (u32)k ^ 0x80000000u);
    mem_write32(ctx, sp + LOG_STK_DK_HI, 0x43300000u);
    const f64 t1 = z * fmadd(ctx, w, fmadd(ctx, w, fmadd(ctx, Lg7, w, Lg5), Lg3), Lg1);
    const f64 t2 = w * fmadd(ctx, w, fmadd(ctx, Lg6, w, Lg4), Lg2);
    const f64 dk = lfd_at(ctx, sp + LOG_STK_DK_HI) - magic;
    const f64 R = t1 + t2;
    if (big) {
        const f64 hfsq = (K(ctx, K_HALF_LOG) * f) * f;
        if (k == 0) { ctx->fpr[1] = f - fnmsub(ctx, s, hfsq + R, hfsq); return; }   /* f - (hfsq - s (hfsq+R)) */
        ctx->fpr[1] = fmsub(ctx, ln2_hi, dk, (hfsq - fmadd(ctx, s, hfsq + R, ln2_lo * dk)) - f);
        return;
    }
    if (k == 0) { ctx->fpr[1] = fnmsub(ctx, s, f - R, f); return; }                 /* f - s (f - R) */
    ctx->fpr[1] = fmsub(ctx, ln2_hi, dk, fmsub(ctx, s, f - R, ln2_lo * dk) - f);
}

/* CodeWarrior's inline sqrt (see math2): x > 0 -> x / sqrt via frsqrte + four Newton steps; the special values
 * otherwise; *r3 gets 0x80580000 where the original loads its float with lis r3. */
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
    ctx->gpr[3] = 0x80580000u;
    if (x == zero) return lfs_at(ctx, F_SQRT_EQ);
    return lfs_at(ctx, F_NAN);
}

/** __ieee754_pow(x, y) - fdlibm e_pow.c: the special cases (y = 0, NaN, y = +-inf, y = +-1, 2, 0.5, x = 0 / inf /
 * +-1, x < 0 with non-integer y), then log2(|x|) in extra precision (t1 + t2, by the bp / dp_h / dp_l split for |y|
 * <= 2^31, or the series near 1 for huge y), y log2|x| = p_h + p_l, overflow / underflow checks, and 2^(p_h+p_l) by
 * the P1..P5 rational form, scaled by 2^n (scalbn when the exponent would underflow); the sign s = -1 for x < 0 and
 * odd integer y. f29-f31 are saved / restored (stfd + psq_st; the psq_l restore rounds their second halves to
 * single). Original 0x8034A068 (144-byte frame). */
void port_ieee754_pow(CPUState* ctx)
{
    const f64 x = ctx->fpr[1], y = ctx->fpr[2];
    const u32 lr0 = ctx->lr;
    const u32 sp = port_frame_enter(ctx, 144);
    port_save_fpr(ctx, sp + POW_STK_SAVE_F31, 31);
    port_save_fpr(ctx, sp + POW_STK_SAVE_F30, 30);
    port_save_fpr(ctx, sp + POW_STK_SAVE_F29, 29);
    stfd_at(ctx, sp + POW_STK_Y, y);
    stfd_at(ctx, sp + POW_STK_X, x);
    const s32 hx = (s32)hi_word(x), hy = (s32)hi_word(y);
    const u32 lx = lo_word(x), ly = lo_word(y);
    const s32 ix = hx & 0x7FFFFFFF, iy = hy & 0x7FFFFFFF;
    ctx->gpr[3] = (u32)hx;
    const f64 one = K(ctx, K_ONE_POW), zero = K(ctx, K_ZERO_POW), huge2 = K(ctx, K_INF);
    f64 r;                                                   /* the result (f1) */
    s32 yisint = 0;
    f64 t1, t2;
    u32 n;                                                   /* r3 in the main path: the sign test, later the exponent */
    if (((u32)iy | ly) == 0) { r = one; goto out; }          /* x**0 = 1 */
    if (ix > 0x7FF00000 || (ix == 0x7FF00000 && lx != 0) || iy > 0x7FF00000 || (iy == 0x7FF00000 && ly != 0)) {
        r = lfd_at(ctx, sp + POW_STK_X) + lfd_at(ctx, sp + POW_STK_Y);     /* NaN */
        goto out;
    }
    if (hx < 0) {                                            /* yisint: 0 non-integer, 1 odd, 2 even */
        if (iy >= 0x43400000) yisint = 2;
        else if (iy >= 0x3FF00000) {
            const s32 k = (iy >> 20) - 1023;
            if (k > 20) {
                const u32 j = ly >> (52 - k);
                if ((j << (52 - k)) == ly) yisint = 2 - (s32)(j & 1u);
            } else if (ly == 0) {
                const s32 j = iy >> (20 - k);
                if ((s32)((u32)j << (20 - k)) == iy) yisint = 2 - (j & 1);
            }
        }
    }
    if (ly == 0) {                                           /* special y */
        if (iy == 0x7FF00000) {                              /* y = +-inf */
            if ((((u32)ix - 0x3FF00000u) | lx) == 0) r = lfd_at(ctx, sp + POW_STK_Y) - lfd_at(ctx, sp + POW_STK_Y);   /* (+-1)**inf */
            else if (ix >= 0x3FF00000) r = hy >= 0 ? lfd_at(ctx, sp + POW_STK_Y) : zero;
            else r = hy < 0 ? fneg(lfd_at(ctx, sp + POW_STK_Y)) : zero;
            goto out;
        }
        if (iy == 0x3FF00000) { r = hy < 0 ? one / lfd_at(ctx, sp + POW_STK_X) : lfd_at(ctx, sp + POW_STK_X); goto out; }   /* y = +-1 */
        if (hy == 0x40000000) { r = lfd_at(ctx, sp + POW_STK_X) * lfd_at(ctx, sp + POW_STK_X); goto out; }                  /* y = 2 */
        if (hy == 0x3FE00000 && hx >= 0) {                   /* y = 0.5: sqrt(x) */
            r = sqrt_inline(ctx, lfd_at(ctx, sp + POW_STK_X), K(ctx, K_HALF_POW), K(ctx, K_THREE), zero);
            goto out;
        }
    }
    {
        const f64 ax = fabs_(lfd_at(ctx, sp + POW_STK_X));
        stfd_at(ctx, sp + POW_STK_AX, ax);
        if (lx == 0 && (ix == 0x7FF00000 || ix == 0 || ix == 0x3FF00000)) {   /* x = +-0, +-inf, +-1 */
            stfd_at(ctx, sp + POW_STK_Z, ax);
            if (hy < 0) stfd_at(ctx, sp + POW_STK_Z, one / ax);     /* z = 1/|x| */
            if (hx < 0) {
                if ((((u32)ix - 0x3FF00000u) | (u32)yisint) == 0) {
                    const f64 d = lfd_at(ctx, sp + POW_STK_Z) - lfd_at(ctx, sp + POW_STK_Z);
                    stfd_at(ctx, sp + POW_STK_Z, d / d);            /* (-1)**non-int is NaN */
                } else if (yisint == 1) stfd_at(ctx, sp + POW_STK_Z, fneg(lfd_at(ctx, sp + POW_STK_Z)));
            }
            r = lfd_at(ctx, sp + POW_STK_Z);
            goto out;
        }
    }
    n = (u32)((hx >> 31) + 1);                               /* 0 for x < 0 */
    ctx->gpr[3] = n;
    if ((n | (u32)yisint) == 0) {                            /* (x<0)**(non-int) is NaN */
        ctx->gpr[3] = 0x80580000u;
        mem_write32(ctx, G_ERRNO, GUEST_EDOM);
        r = lfs_at(ctx, F_NAN);
        goto out;
    }
    if (iy > 0x41E00000) {                                   /* |y| > 2^31 */
        if (iy > 0x43F00000) {                               /* |y| > 2^64: must over/underflow */
            if (ix <= 0x3FEFFFFF) { r = hy < 0 ? huge2 : zero; goto out; }
            if (ix >= 0x3FF00000) { r = hy > 0 ? huge2 : zero; goto out; }
        }
        if (ix < 0x3FEFFFFF) { r = hy < 0 ? huge2 : zero; goto out; }   /* over/underflow if x is not close to 1 */
        if (ix > 0x3FF00000) { r = hy > 0 ? huge2 : zero; goto out; }
        /* |1 - x| tiny: log(x) by its series */
        const f64 t = lfd_at(ctx, sp + POW_STK_X) - one;
        const f64 w = (t * t) * fnmsub(ctx, t, fnmsub(ctx, K(ctx, K_QUARTER), t, K(ctx, K_THIRD_POW)), K(ctx, K_HALF_POW));
        stfd_at(ctx, sp + POW_STK_TMP, t);
        const f64 u = K(ctx, K_IVLN2_H) * t;                     /* ivln2_h t */
        const f64 v = fmsub(ctx, K(ctx, K_IVLN2_L), t, K(ctx, K_IVLN2) * w);   /* t ivln2_l - w ivln2 */
        t1 = low_cleared(ctx, sp + POW_STK_T1, u + v);
        t2 = v - (t1 - u);
    } else {
        s32 nn = 0;
        f64 axv = lfd_at(ctx, sp + POW_STK_AX);
        s32 ixx = ix;
        if (ixx < 0x00100000) {                              /* subnormal x: scale by 2^53 */
            nn = -53;
            axv = axv * K(ctx, K_TWO53);
            stfd_at(ctx, sp + POW_STK_AX, axv);
            ixx = (s32)mem_read32(ctx, sp + POW_STK_AX);
        }
        const s32 j = ixx & 0x000FFFFF;
        s32 hxn = j | 0x3FF00000;
        nn += (ixx >> 20) - 1023;
        s32 k;
        if (j <= 0x3988E) k = 0;                             /* |x| < sqrt(3/2) */
        else if (j < 0xBB67A) k = 1;                         /* |x| < sqrt(3) */
        else { k = 0; nn += 1; hxn -= 0x00100000; }
        mem_write32(ctx, sp + POW_STK_AX, (u32)hxn);
        const u32 tab = POW_TAB + 8u * (u32)k;
        axv = lfd_at(ctx, sp + POW_STK_AX);
        const f64 bp = lfd_at(ctx, tab);
        const f64 u = axv - bp;                              /* bp = 1 or 1.5 */
        const f64 v = one / (axv + bp);
        stfd_at(ctx, sp + POW_STK_TH, zero);
        const f64 ss = u * v;
        mem_write32(ctx, sp + POW_STK_TH, (u32)((((s32)hxn >> 1) | 0x20000000) + 0x00080000) + ((u32)k << 18));
        const f64 t_h = lfd_at(ctx, sp + POW_STK_TH);
        const f64 s2 = ss * ss;
        const f64 s_h = low_cleared(ctx, sp + POW_STK_SH, ss);
        const f64 t_l = axv - (t_h - bp);
        const f64 L1 = K(ctx, K_L1), L2 = K(ctx, K_L2), L3 = K(ctx, K_L3), L4 = K(ctx, K_L4), L5 = K(ctx, K_L5),
                  L6 = K(ctx, K_L6), three = K(ctx, K_THREE), cp = K(ctx, K_CP), cp_l = K(ctx, K_CP_L),
                  cp_h = K(ctx, K_CP_H), magic = K(ctx, K_INT_MAGIC_POW);
        const f64 s_l = v * fnmsub(ctx, s_h, t_l, fnmsub(ctx, s_h, t_h, u));   /* v ((u - s_h t_h) - s_h t_l) */
        const f64 dp_l = lfd_at(ctx, tab + 32), dp_h = lfd_at(ctx, tab + 16);
        const f64 s_h2 = s_h * s_h;
        const f64 tn = int_to_double(ctx, sp + POW_STK_N_DBL, nn, magic);
        f64 rr = (s2 * s2) * fmadd(ctx, s2, fmadd(ctx, s2, fmadd(ctx, s2, fmadd(ctx, s2, fmadd(ctx, L6, s2, L5), L4), L3), L2), L1);
        rr = fmadd(ctx, s_l, s_h + ss, rr);
        stfd_at(ctx, sp + POW_STK_TMP, tn);
        const f64 th = low_cleared(ctx, sp + POW_STK_TH, (three + s_h2) + rr);
        const f64 uu = s_h * th;
        const f64 vv = fmadd(ctx, s_l, th, (rr - ((th - three) - s_h2)) * ss);
        const f64 p_h = low_cleared(ctx, sp + POW_STK_PH, uu + vv);
        const f64 p_l = vv - (p_h - uu);
        const f64 z_h = cp_h * p_h;
        const f64 z_l = dp_l + fmadd(ctx, cp_l, p_h, cp * p_l);
        t1 = low_cleared(ctx, sp + POW_STK_T1, tn + ((z_h + z_l) + dp_h));
        t2 = z_l - (((t1 - tn) - dp_h) - z_h);
    }
    {
        /* s = -1 if x < 0 and y is an odd integer */
        const f64 s = ((n | ((u32)yisint - 1u)) == 0) ? K(ctx, K_NEG_ONE) : one;
        const f64 yv = lfd_at(ctx, sp + POW_STK_Y);
        ctx->gpr[3] = 0;
        t1 = lfd_at(ctx, sp + POW_STK_T1);
        const f64 y1 = low_cleared(ctx, sp + POW_STK_Y1, yv);
        const f64 p_l = fmadd(ctx, t1, yv - y1, yv * t2);   /* (y - y1) t1 + y t2 */
        f64 p_h = y1 * t1;
        stfd_at(ctx, sp + POW_STK_PH, p_h);
        const f64 z = p_l + p_h;
        stfd_at(ctx, sp + POW_STK_Z, z);
        const s32 j = (s32)mem_read32(ctx, sp + POW_STK_Z);
        const u32 i = mem_read32(ctx, sp + 84);
        const f64 huge = K(ctx, K_HUGE), tiny = K(ctx, K_TINY);
        if (j >= 0x40900000) {                               /* z >= 1024 */
            if ((((u32)j - 0x40900000u) | i) != 0 || K(ctx, K_OVT) + p_l > z - p_h) { r = huge * (huge * s); goto out; }
        } else {
            ctx->gpr[3] = 0x40910000u;
            if ((j & 0x7FFFFFFF) >= 0x4090CC00) {            /* z <= -1075 */
                ctx->gpr[3] = (u32)j + 0x3F6F0000u;
                if ((((u32)j + 0x3F6F3400u) | i) != 0 || p_l <= z - p_h) { r = tiny * (tiny * s); goto out; }
            }
        }
        /* 2^(p_h + p_l) = 2^n 2^(p_h + p_l - n), n = round(p_h + p_l) */
        const u32 iz = (u32)j & 0x7FFFFFFFu;
        s32 kk = (s32)((u32)j >> 20) & 0x7FF;
        n = 0;
        ctx->gpr[3] = 0;
        if ((s32)iz > 0x3FE00000) {                          /* |z| > 0.5: n = [z + 0.5] */
            const s32 nz = j + (0x00100000 >> (kk + 1 - 1023));
            stfd_at(ctx, sp + POW_STK_TMP, zero);
            kk = (s32)(((u32)nz & 0x7FFFFFFFu) >> 20) - 1023;
            mem_write32(ctx, sp + POW_STK_TMP, (u32)nz & ~(u32)(0x000FFFFF >> kk));
            n = (u32)(((s32)(((u32)nz & 0x000FFFFFu) | 0x00100000u)) >> (20 - kk));
            if (j < 0) n = 0u - n;
            ctx->gpr[3] = n;
            p_h = lfd_at(ctx, sp + POW_STK_PH) - lfd_at(ctx, sp + POW_STK_TMP);
            stfd_at(ctx, sp + POW_STK_PH, p_h);
        }
        p_h = lfd_at(ctx, sp + POW_STK_PH);
        const f64 lg2 = K(ctx, K_LN2_POW), lg2_h = K(ctx, K_LG2_H), lg2_l = K(ctx, K_LG2_L), two = K(ctx, K_TWO_POW),
                  P1 = K(ctx, K_P1), P2 = K(ctx, K_P2), P3 = K(ctx, K_P3), P4 = K(ctx, K_P4), P5 = K(ctx, K_P5);
        const f64 t = low_cleared(ctx, sp + POW_STK_TMP, p_l + p_h);
        const f64 u = lg2_h * t;
        const f64 v = fmadd(ctx, lg2, p_l - (t - p_h), lg2_l * t);
        const f64 zz = u + v;
        const f64 tt = zz * zz;
        stfd_at(ctx, sp + POW_STK_Z, zz);
        const f64 w = v - (zz - u);
        stfd_at(ctx, sp + POW_STK_TMP, tt);
        const f64 c = tt * fmadd(ctx, tt, fmadd(ctx, tt, fmadd(ctx, tt, fmadd(ctx, P5, tt, P4), P3), P2), P1);
        const f64 tt1 = zz - c;
        stfd_at(ctx, sp + POW_STK_T1, tt1);
        const f64 rq = (zz * tt1) / (tt1 - two) - fmadd(ctx, zz, w, w);   /* (z t1)/(t1-2) - (w + z w) */
        const f64 zr = one - (rq - zz);
        stfd_at(ctx, sp + POW_STK_Z, zr);
        const u32 hz = mem_read32(ctx, sp + POW_STK_Z) + (n << 20);
        if ((s32)hz >> 20 <= 0) {                            /* subnormal output: scalbn(z, n) */
            ctx->fpr[1] = zr;
            guest_call(ctx, FN_SCALBN, n);
            ctx->lr = 0x8034A8B0u;
            stfd_at(ctx, sp + POW_STK_Z, ctx->fpr[1]);
        } else {
            mem_write32(ctx, sp + POW_STK_Z, hz);
        }
        r = s * lfd_at(ctx, sp + POW_STK_Z);
    }
out:
    ctx->fpr[1] = r;
    for (u32 reg = 29; reg <= 31; reg++) {                   /* psq_l then lfd: the second half returns as a single */
        const u32 at = sp + POW_STK_SAVE_F29 + 16u * (reg - 29);
        union { u32 u; f32 f; } q = { mem_read32(ctx, at + 12) };
        ctx->ps1[reg] = (f64)q.f;
        ctx->fpr[reg] = lfd_at(ctx, at);
    }
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 144);
}

/* the public wrappers: a 16-byte frame and the call */
static void wrap(CPUState* ctx, u32 fn, u32 ret)
{
    const u32 lr0 = ctx->lr;
    port_frame_enter(ctx, 16);
    guest_call(ctx, fn, ctx->gpr[3]);
    ctx->lr = ret;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 16);
}
/** log(x) = __ieee754_log(x). Original 0x8034CA98. */
void port_log(CPUState* ctx) { wrap(ctx, FN_LOG, 0x8034CAA8u); }
/** pow(x, y) = __ieee754_pow(x, y). Original 0x8034CAB8. */
void port_pow(CPUState* ctx) { wrap(ctx, FN_POW, 0x8034CAC8u); }
