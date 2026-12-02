/* math1 - the MSL C library's trigonometry (Sun fdlibm, as Metrowerks ships it): sin / cos / tan, their float
 * wrappers, the kernels and the argument reduction (0x8034A8F4..0x8034CB44), 2026-11-22.
 *
 * Every rotation the game builds goes through sinf / cosf (MTXRotRad, the Ninja angle functions): about six million
 * calls in a two-minute battle. The results must match the recompiled originals bit for bit, so this is fdlibm's C
 * with the compiler's choices made explicit:
 *   - CodeWarrior fused a*b+c into fmadd / fmsub / fnmsub; those are the core's ppc_fma (one rounding, PPC NaN rules)
 *     through fmadd() / fmsub() / fnmsub() below; every other + - * / is a plain double operation as written;
 *   - the polynomial coefficients and other constants are read from the game's constant pool (r2) and tables, not
 *     retyped;
 *   - (int) conversions are the core's fctiwz (ppc_fctiw), (double)(int) the 0x43300000 magic-number subtraction,
 *     both through the stack words the original uses;
 *   - the stack frame words each original writes (back chain, the spilled argument, temporaries, saved registers)
 *     are written too, and r3 is left as the original leaves it (the verifier compares it).
 *
 *   0x8034A8F4 __ieee754_rem_pio2   0x8034AC94 __kernel_cos   0x8034BBDC __kernel_sin   0x8034BC7C __kernel_tan
 *   0x8034C1FC cos                  0x8034C8E8 sin            0x8034C9C0 tan
 *   0x8034CAD8 tanf                 0x8034CAFC sinf           0x8034CB20 cosf
 * __kernel_rem_pio2 (0x8034AD88, huge arguments only) stays recompiled and is called.
 */
#include "port.h"

enum { FN_REM_PIO2 = 0x8034A8F4u, FN_KERNEL_REM_PIO2 = 0x8034AD88u, FN_K_COS = 0x8034AC94u, FN_K_SIN = 0x8034BBDCu,
       FN_K_TAN = 0x8034BC7Cu, FN_COS = 0x8034C1FCu, FN_SIN = 0x8034C8E8u, FN_TAN = 0x8034C9C0u };
static const u32 NPIO2_HW = G_NPIO2_HW;    /* fdlibm npio2_hw[32]: high words of n*pi/2 */
static const u32 IPIO2 = G_IPIO2;       /* fdlibm ipio2[]: 2/pi in 24-bit chunks */
static const u32 TAN_T = G_TAN_T;       /* fdlibm k_tan T[13] */
/* constant-pool doubles, as negative offsets from r2 (K() reads GUEST_R2 - offset); values via tools/port_peek.py */
enum {
    POOL_ZERO_TAN_Y = 9392,   /* f64 0.0 */
    POOL_ZERO_SIN_Y = 9400,   /* f64 0.0 */
    POOL_ZERO_COS_Y = 9472,   /* f64 0.0 */
    POOL_MAGIC_TAN = 9536,   /* f64 2^52 + 2^31 (0x4330000080000000) */
    POOL_TWO = 9544,   /* f64 2.0 */
    POOL_ZERO_TAN = 9552,   /* f64 0.0 */
    POOL_PIO4_LO = 9560,   /* f64 3.061616997868383e-17 */
    POOL_PIO4 = 9568,   /* f64 0.7853981633974483 */
    POOL_MINUS_ONE = 9576,   /* f64 -1.0 */
    POOL_ONE_TAN = 9584,   /* f64 1.0 */
    POOL_HALF_SIN = 9592,   /* f64 0.5 */
    POOL_S1 = 9600,   /* f64 -0.16666666666666632 */
    POOL_S6 = 9608,   /* f64 1.58969099521155e-10 */
    POOL_S5 = 9616,   /* f64 -2.5050760253406863e-08 */
    POOL_S4 = 9624,   /* f64 2.7557313707070068e-06 */
    POOL_S3 = 9632,   /* f64 -0.0001984126982985795 */
    POOL_S2 = 9640,   /* f64 0.00833333333332249 */
    POOL_QX_HIGH = 9712,   /* f64 0.28125 */
    POOL_HALF_COS = 9720,   /* f64 0.5 */
    POOL_C6 = 9728,   /* f64 -1.1359647557788195e-11 */
    POOL_C5 = 9736,   /* f64 2.087572321298175e-09 */
    POOL_C4 = 9744,   /* f64 -2.7557314351390663e-07 */
    POOL_C3 = 9752,   /* f64 2.480158728947673e-05 */
    POOL_C2 = 9760,   /* f64 -0.001388888888887411 */
    POOL_C1 = 9768,   /* f64 0.0416666666666666 */
    POOL_ONE_COS = 9776,   /* f64 1.0 */
    POOL_MAGIC_REM = 9784,   /* f64 2^52 + 2^31 (0x4330000080000000) */
    POOL_TWO24 = 9792,   /* f64 16777216.0: 2^24 */
    POOL_PIO2_3T = 9800,   /* f64 8.4784276603689e-32: pi/2 - pio2_1 - pio2_2 - pio2_3 */
    POOL_PIO2_3 = 9808,   /* f64 2.0222662487111665e-21: third 33 bits */
    POOL_INVPIO2 = 9816,   /* f64 0.6366197723675814: 2/pi */
    POOL_HALF_REM = 9824,   /* f64 0.5 */
    POOL_PIO2_2T = 9832,   /* f64 2.0222662487959506e-21: pi/2 - pio2_1 - pio2_2 */
    POOL_PIO2_2 = 9840,   /* f64 6.077100506303966e-11: second 33 bits */
    POOL_PIO2_1T = 9848,   /* f64 6.077100506506192e-11: pi/2 - pio2_1 */
    POOL_PIO2_1 = 9856,   /* f64 1.5707963267341256: first 33 bits of pi/2 */
    POOL_ZERO_REM = 9864,   /* f64 0.0 */
};
/* stack slots of the 32/64/96-byte frames (the other temporaries stay raw: their meaning changes per function) */
enum { STK_X_SPILL = 8, STK_Y0 = 16, STK_Y1 = 24, Y1_OFFSET = 8 /* y[1] follows y[0] in the caller's array */ };

/* ---- doubles in guest memory and their words ---- */
static inline u64 d_bits(f64 d) { union { f64 d; u64 u; } x = { d }; return x.u; }
static inline f64 d_from(u64 u) { union { u64 u; f64 d; } x = { u }; return x.d; }
static inline u32 hi_word(f64 d) { return (u32)(d_bits(d) >> 32); }
static inline f64 lfd_at(CPUState* ctx, u32 a) { return d_from(((u64)mem_read32(ctx, a) << 32) | mem_read32(ctx, a + 4)); }
static inline void stfd_at(CPUState* ctx, u32 a, f64 v) {
    const u64 u = d_bits(v);
    mem_write32(ctx, a, (u32)(u >> 32));
    mem_write32(ctx, a + 4, (u32)u);
}
static inline f64 K(CPUState* ctx, u32 neg_off) { return lfd_at(ctx, GUEST_R2 - neg_off); }   /* lfd -neg_off(r2) */

/* ---- the PPC operations the compiler emitted ---- */
static inline f64 fmadd(CPUState* ctx, f64 a, f64 c, f64 b) { f64 r = 0; ppc_fma(ctx, a, c, b, false, false, false, &r); return r; }
static inline f64 fmsub(CPUState* ctx, f64 a, f64 c, f64 b) { f64 r = 0; ppc_fma(ctx, a, c, b, false, true, false, &r); return r; }
static inline f64 fnmsub(CPUState* ctx, f64 a, f64 c, f64 b) { f64 r = 0; ppc_fma(ctx, a, c, b, false, true, true, &r); return r; }
static inline u64 fctiwz(CPUState* ctx, f64 x) { u64 r = 0; ppc_fctiw(ctx, x, true, &r); return r; }
static inline f64 fneg(f64 x) { return d_from(d_bits(x) ^ 0x8000000000000000ull); }
static inline f64 fabs_(f64 x) { return d_from(d_bits(x) & 0x7FFFFFFFFFFFFFFFull); }
/* (double)n the CodeWarrior way: the words 0x43300000, n ^ 0x80000000 at `at`, minus 2^52 + 2^31 */
static inline f64 int_to_double(CPUState* ctx, u32 at, s32 n, f64 magic) {
    mem_write32(ctx, at, 0x43300000u);
    mem_write32(ctx, at + 4, (u32)n ^ 0x80000000u);
    return lfd_at(ctx, at) - magic;
}

/* a call to another math function: arguments in f1 / f2 / r3 as the original sets them; result f1 (r3 for
 * rem_pio2); LR left at the return address like the original's bl */
static inline f64 call_d(CPUState* ctx, u32 fn, f64 x, f64 y, u32 r3, u32 ret) {
    ctx->fpr[1] = x; ctx->fpr[2] = y;
    guest_call(ctx, fn, r3);
    ctx->lr = ret;
    return ctx->fpr[1];
}
static inline void set_fpr_ps0(CPUState* ctx, f64 v) { ctx->fpr[1] = v; }

/** __kernel_sin(x, y, iy) - sin on [-pi/4, pi/4] (x + y is the reduced argument, y its tail; iy = 0: y is 0).
 * sin(x) ~ x + S1 x^3 + ... + S6 x^13. Original 0x8034BBDC (leaf, 32-byte frame). */
void port_kernel_sin(CPUState* ctx)
{
    const f64 x = ctx->fpr[1], y = ctx->fpr[2];
    const u32 iy = ctx->gpr[3];
    const u32 sp = ctx->gpr[1] - 32;
    mem_write32(ctx, sp, ctx->gpr[1]);
    stfd_at(ctx, sp + STK_X_SPILL, x);
    const u32 ix = hi_word(x) & 0x7FFFFFFFu;
    if (ix < 0x3E400000u) {                                  /* |x| < 2^-27: sin(x) = x (with inexact) */
        const u64 t = fctiwz(ctx, x);
        stfd_at(ctx, sp + 16, d_from(t));
        if ((u32)t == 0) return;                             /* f1 is still x */
    }
    const f64 S1 = K(ctx, POOL_S1), S2 = K(ctx, POOL_S2), S3 = K(ctx, POOL_S3), S4 = K(ctx, POOL_S4), S5 = K(ctx, POOL_S5),
              S6 = K(ctx, POOL_S6), half = K(ctx, POOL_HALF_SIN);
    const f64 z = x * x, v = z * x;
    const f64 r = fmadd(ctx, z, fmadd(ctx, z, fmadd(ctx, z, fmadd(ctx, S6, z, S5), S4), S3), S2);
    if (iy == 0)
        set_fpr_ps0(ctx, fmadd(ctx, v, fmadd(ctx, z, r, S1), x));                         /* x + v (S1 + z r) */
    else
        set_fpr_ps0(ctx, x - fnmsub(ctx, S1, v, fmsub(ctx, z, fmsub(ctx, half, y, v * r), y)));
        /* x - ((z (half y - v r) - y) - v S1) */
}

/** __kernel_cos(x, y) - cos on [-pi/4, pi/4]: 1 - (z/2 - (z r - x y)), z = x^2, r = z (C1 + ... + C6 z^5);
 * for |x| >= 0.3 the 1 - qx split keeps the precision (qx = x^2/4 truncated, or 0.28125 above 0.78125).
 * r3 is left with the high word it computed. Original 0x8034AC94 (leaf, 32-byte frame). */
void port_kernel_cos(CPUState* ctx)
{
    const f64 x = ctx->fpr[1], y = ctx->fpr[2];
    const u32 sp = ctx->gpr[1] - 32;
    mem_write32(ctx, sp, ctx->gpr[1]);
    stfd_at(ctx, sp + STK_X_SPILL, x);
    const u32 hx = hi_word(x), ix = hx & 0x7FFFFFFFu;
    ctx->gpr[3] = hx;
    const f64 one = K(ctx, POOL_ONE_COS);
    if (ix < 0x3E400000u) {                                  /* |x| < 2^-27: 1 */
        const u64 t = fctiwz(ctx, x);
        stfd_at(ctx, sp + 24, d_from(t));
        if ((u32)t == 0) { set_fpr_ps0(ctx, one); return; }
    }
    ctx->gpr[3] = 0x3FD30000u;
    const f64 C1 = K(ctx, POOL_C1), C2 = K(ctx, POOL_C2), C3 = K(ctx, POOL_C3), C4 = K(ctx, POOL_C4), C5 = K(ctx, POOL_C5),
              C6 = K(ctx, POOL_C6), half = K(ctx, POOL_HALF_COS);
    const f64 z = x * x;
    const f64 r = z * fmadd(ctx, z, fmadd(ctx, z, fmadd(ctx, z, fmadd(ctx, z, fmadd(ctx, C6, z, C5), C4), C3), C2), C1);
    if (ix < 0x3FD33333u) {                                  /* |x| < 0.3 */
        set_fpr_ps0(ctx, one - fmsub(ctx, half, z, fmsub(ctx, z, r, x * y)));
        return;
    }
    f64 qx;
    if (ix > 0x3FE90000u) {                                  /* |x| > 0.78125 */
        qx = K(ctx, POOL_QX_HIGH);                                   /* 0.28125 */
        stfd_at(ctx, sp + 16, qx);
    } else {                                                 /* x/4 with the low word cleared */
        ctx->gpr[3] = ix - 0x00200000u;
        mem_write32(ctx, sp + 16, ix - 0x00200000u);
        mem_write32(ctx, sp + 20, 0);
        qx = lfd_at(ctx, sp + 16);
    }
    const f64 hz = fmsub(ctx, half, z, qx), a = one - qx;   /* hz = z/2 - qx */
    set_fpr_ps0(ctx, a - (hz - fmsub(ctx, z, r, x * y)));
}

/** __kernel_tan(x, y, k) - tan on [-pi/4, pi/4] (k = 1) or -1/tan (k = -1): for |x| >= 0.6744 it works on
 * pi/4 - x; tan ~ x + T0 x^3 + ... (13 terms, odd and even halves interleaved); -1/tan is computed with the
 * low words cleared for precision. f31 is used and restored (its frame save is a stfd + a psq_st, and the psq_l
 * restore rounds f31's second half to single). Original 0x8034BC7C (leaf, 64-byte frame). */
void port_kernel_tan(CPUState* ctx)
{
    f64 x = ctx->fpr[1], y = ctx->fpr[2];
    const s32 k = (s32)ctx->gpr[3];
    const u32 sp = ctx->gpr[1] - 64;
    mem_write32(ctx, sp, ctx->gpr[1]);
    port_save_fpr(ctx, sp + 48, 31);
    stfd_at(ctx, sp + STK_X_SPILL, x);
    const u32 hx = hi_word(x), ix = hx & 0x7FFFFFFFu;
    const f64 one = K(ctx, POOL_ONE_TAN), minus_one = K(ctx, POOL_MINUS_ONE);
    f64 result;
    if (ix < 0x3E300000u) {                                  /* |x| < 2^-28 */
        const u64 t = fctiwz(ctx, x);
        stfd_at(ctx, sp + 32, d_from(t));
        if ((u32)t == 0) {
            const u32 lo = mem_read32(ctx, sp + 12);
            if (((ix | lo) | ((u32)k + 1u)) == 0) result = one / fabs_(x);           /* x == 0, k == -1 */
            else if (k == 1) result = x;
            else result = minus_one / x;
            goto done;
        }
    }
    const bool big = ix >= 0x3FE59428u;                      /* |x| >= 0.6744 */
    if (big) {
        if ((s32)hx < 0) { y = fneg(y); x = fneg(x); stfd_at(ctx, sp + STK_X_SPILL, x); }
        const f64 pio4lo = K(ctx, POOL_PIO4_LO), pio4 = K(ctx, POOL_PIO4);
        const f64 w = pio4lo - y, z = pio4 - x;
        stfd_at(ctx, sp + 24, z);
        x = z + w;
        stfd_at(ctx, sp + STK_X_SPILL, x);
        y = K(ctx, POOL_ZERO_TAN);                                    /* 0.0 */
    }
    {
        f64 T[13];
        for (u32 i = 0; i < 13; i++) T[i] = lfd_at(ctx, TAN_T + 8 * i);
        const f64 z = x * x, w = z * z, s = z * x;
        /* r = T1 + w (T3 + ... T11): odd terms; v = z (T2 + w (T4 + ... T12)): even terms (fdlibm's split) */
        const f64 e1 = fmadd(ctx, w, T[12], T[10]);
        const f64 o1 = fmadd(ctx, w, T[11], T[9]);
        const f64 e2 = fmadd(ctx, w, e1, T[8]);
        const f64 o2 = fmadd(ctx, w, o1, T[7]);
        stfd_at(ctx, sp + 24, z);
        const f64 e3 = fmadd(ctx, w, e2, T[6]);
        const f64 o3 = fmadd(ctx, w, o2, T[5]);
        const f64 e4 = fmadd(ctx, w, e3, T[4]);
        const f64 o4 = fmadd(ctx, w, o3, T[3]);
        const f64 e5 = fmadd(ctx, w, e4, T[2]);
        const f64 r_odd = fmadd(ctx, w, o4, T[1]);
        const f64 v = z * e5;
        const f64 r = fmadd(ctx, T[0], s, fmadd(ctx, z, fmadd(ctx, s, r_odd + v, y), y));   /* y + z (s (r+v) + y) + T0 s */
        const f64 wsum = x + r;
        if (big) {
            const f64 magic = K(ctx, POOL_MAGIC_TAN), two = K(ctx, POOL_TWO);
            const f64 vk = int_to_double(ctx, sp + 32, k, magic);
            const f64 sign = int_to_double(ctx, sp + 40, 1 - (s32)((hx >> 30) & 2u), magic);
            const f64 t = wsum * wsum / (wsum + vk) - r;
            result = sign * fnmsub(ctx, two, x - t, vk);    /* (1 - 2 (hx<0)) (v - 2 (x - (w^2/(w+v) - r))) */
        } else if (k == 1) {
            result = wsum;
        } else {                                             /* -1 / (x + r) with the low words cleared */
            const f64 a = minus_one / wsum;
            stfd_at(ctx, sp + 24, wsum);
            mem_write32(ctx, sp + 28, 0);
            const f64 zz = lfd_at(ctx, sp + 24);
            stfd_at(ctx, sp + 16, a);
            mem_write32(ctx, sp + 20, 0);
            const f64 tt = lfd_at(ctx, sp + 16);
            const f64 vv = r - (zz - x);
            const f64 ss = fmadd(ctx, tt, zz, one);
            result = fmadd(ctx, a, fmadd(ctx, tt, vv, ss), tt);   /* t + a (s + t v) */
        }
    }
done:
    set_fpr_ps0(ctx, result);
    {   /* psq_l f31, 56(r1) then lfd f31, 48(r1): the second half comes back as the single it was saved as */
        union { u32 u; f32 f; } q = { mem_read32(ctx, sp + 60) };
        ctx->ps1[31] = (f64)q.f;
    }
    ctx->fpr[31] = lfd_at(ctx, sp + 48);
}

/** __ieee754_rem_pio2(x, y) -> n: x = n pi/2 + y[0] + y[1] (|y| <= pi/4). |x| <= pi/4: n = 0; |x| < 3pi/4: one
 * subtraction of the two- or three-part pi/2; |x| <= 2^19 pi/2: n = round(|x| 2/pi), Cody-Waite in up to three
 * steps (fdlibm's "medium"); Inf / NaN: y = x - x; larger: the 24-bit chunks of x go to __kernel_rem_pio2.
 * r30 / r31 hold y / the high word across the kernel call, as in the original. Original 0x8034A8F4 (96-byte frame). */
void port_ieee754_rem_pio2(CPUState* ctx)
{
    const f64 x = ctx->fpr[1];
    const u32 yp = ctx->gpr[3];
    const u32 s30 = ctx->gpr[30], s31 = ctx->gpr[31], lr0 = ctx->lr;
    const u32 sp = port_frame_enter(ctx, 96);
    mem_write32(ctx, sp + 92, s31);
    stfd_at(ctx, sp + STK_X_SPILL, x);
    const u32 hx = hi_word(x);
    mem_write32(ctx, sp + 88, s30);
    ctx->gpr[30] = yp; ctx->gpr[31] = hx;
    const u32 ix = hx & 0x7FFFFFFFu;
    const f64 zero = K(ctx, POOL_ZERO_REM), pio2_1 = K(ctx, POOL_PIO2_1), pio2_1t = K(ctx, POOL_PIO2_1T), pio2_2 = K(ctx, POOL_PIO2_2),
              pio2_2t = K(ctx, POOL_PIO2_2T);
    s32 n;
    if (ix <= 0x3FE921FBu) {                                 /* |x| <= pi/4: no reduction */
        stfd_at(ctx, yp, x);
        n = 0;
        stfd_at(ctx, yp + Y1_OFFSET, zero);
    } else if (ix < 0x4002D97Cu) {                           /* |x| < 3pi/4: n = +-1 */
        const bool near = ix == 0x3FF921FBu;                 /* 33+53 bits of pi/2 are not enough near pi/2 */
        if ((s32)hx > 0) {
            f64 z = x - pio2_1;
            stfd_at(ctx, sp + 16, z);
            if (!near) {
                stfd_at(ctx, yp, z - pio2_1t);
                stfd_at(ctx, yp + Y1_OFFSET, (z - lfd_at(ctx, yp)) - pio2_1t);
            } else {
                z = z - pio2_2;
                stfd_at(ctx, sp + 16, z);
                stfd_at(ctx, yp, z - pio2_2t);
                stfd_at(ctx, yp + Y1_OFFSET, (z - lfd_at(ctx, yp)) - pio2_2t);
            }
            n = 1;
            ctx->fpr[1] = near ? pio2_2t : pio2_1t;          /* f1 is left holding the tail it loaded last */
        } else {
            f64 z = pio2_1 + x;
            stfd_at(ctx, sp + 16, z);
            if (!near) {
                stfd_at(ctx, yp, pio2_1t + z);
                stfd_at(ctx, yp + Y1_OFFSET, pio2_1t + (z - lfd_at(ctx, yp)));
            } else {
                z = z + pio2_2;
                stfd_at(ctx, sp + 16, z);
                stfd_at(ctx, yp, pio2_2t + z);
                stfd_at(ctx, yp + Y1_OFFSET, pio2_2t + (z - lfd_at(ctx, yp)));
            }
            n = -1;
            ctx->fpr[1] = near ? pio2_2t : pio2_1t;
        }
    } else if (ix <= 0x413921FBu) {                          /* medium: |x| <= 2^19 pi/2 */
        const f64 invpio2 = K(ctx, POOL_INVPIO2), half = K(ctx, POOL_HALF_REM), magic = K(ctx, POOL_MAGIC_REM);
        const f64 t = fabs_(x);
        mem_write32(ctx, sp + 56, 0x43300000u);
        const u64 nb = fctiwz(ctx, fmadd(ctx, invpio2, t, half));
        stfd_at(ctx, sp + 48, d_from(nb));
        n = (s32)mem_read32(ctx, sp + 52);
        mem_write32(ctx, sp + 60, (u32)n ^ 0x80000000u);
        const f64 fn = lfd_at(ctx, sp + 56) - magic;
        f64 r = fnmsub(ctx, pio2_1, fn, t);                 /* t - fn pio2_1 (1st 33 bits of pi/2) */
        f64 w = pio2_1t * fn;
        if (n < 32 && ix != mem_read32(ctx, NPIO2_HW + 4u * (u32)(n - 1))) {
            stfd_at(ctx, yp, r - w);                         /* quick check: no cancellation */
        } else {
            stfd_at(ctx, yp, r - w);
            const s32 j = (s32)ix >> 20;
            if (j - (s32)((mem_read32(ctx, yp) >> 20) & 0x7FFu) > 16) {      /* 2nd iteration: 118 bits */
                const f64 t2 = r, pio2_3 = K(ctx, POOL_PIO2_3), pio2_3t = K(ctx, POOL_PIO2_3T);
                const f64 w2 = K(ctx, POOL_PIO2_2) * fn;
                r = t2 - w2;
                w = fmsub(ctx, K(ctx, POOL_PIO2_2T), fn, (t2 - r) - w2);
                stfd_at(ctx, yp, r - w);
                if (j - (s32)((mem_read32(ctx, yp) >> 20) & 0x7FFu) > 49) {  /* 3rd iteration: 151 bits */
                    const f64 t3 = r, w3 = pio2_3 * fn;
                    r = t3 - w3;
                    w = fmsub(ctx, pio2_3t, fn, (t3 - r) - w3);
                    stfd_at(ctx, yp, r - w);
                }
            }
        }
        stfd_at(ctx, yp + Y1_OFFSET, (r - lfd_at(ctx, yp)) - w);
        ctx->fpr[1] = w;                                     /* f1 is left holding w */
        if ((s32)hx < 0) {
            n = -n;
            stfd_at(ctx, yp, fneg(lfd_at(ctx, yp)));
            stfd_at(ctx, yp + Y1_OFFSET, fneg(lfd_at(ctx, yp + Y1_OFFSET)));
        }
    } else if (ix >= 0x7FF00000u) {                          /* Inf or NaN */
        const f64 d = x - x;
        n = 0;
        stfd_at(ctx, yp + Y1_OFFSET, d);
        stfd_at(ctx, yp, d);
    } else {                                                 /* huge: x in 24-bit chunks for __kernel_rem_pio2 */
        const s32 e0 = ((s32)ix >> 20) - 1046;               /* e0 = ilogb(|x|) - 23 */
        const f64 magic = K(ctx, POOL_MAGIC_REM), two24 = K(ctx, POOL_TWO24);
        mem_write32(ctx, sp + 48, 0x43300000u);
        mem_write32(ctx, sp + 20, mem_read32(ctx, sp + 12));
        mem_write32(ctx, sp + 16, ix - ((u32)e0 << 20));
        f64 z = lfd_at(ctx, sp + 16);                        /* |x| scaled to [2^23, 2^24) */
        mem_write32(ctx, sp + 72, 0x43300000u);
        u64 b = fctiwz(ctx, z);
        stfd_at(ctx, sp + 56, d_from(b));
        mem_write32(ctx, sp + 52, mem_read32(ctx, sp + 60) ^ 0x80000000u);
        const f64 tx0 = lfd_at(ctx, sp + 48) - magic;
        stfd_at(ctx, sp + 24, tx0);
        z = two24 * (z - tx0);
        stfd_at(ctx, sp + 16, z);
        b = fctiwz(ctx, z);
        stfd_at(ctx, sp + 64, d_from(b));
        mem_write32(ctx, sp + 76, mem_read32(ctx, sp + 68) ^ 0x80000000u);
        const f64 tx1 = lfd_at(ctx, sp + 72) - magic;
        stfd_at(ctx, sp + 32, tx1);
        z = two24 * (z - tx1);
        stfd_at(ctx, sp + 16, z);
        stfd_at(ctx, sp + 40, z);                            /* tx[2] */
        u32 nx = 3, at = sp + 48;
        while (zero == lfd_at(ctx, at - 8)) { at -= 8; nx--; }   /* skip zero chunks at the end */
        ctx->fpr[1] = zero;
        ctx->gpr[4] = yp; ctx->gpr[5] = (u32)e0; ctx->gpr[6] = nx; ctx->gpr[7] = 2; ctx->gpr[8] = IPIO2;
        n = (s32)guest_call(ctx, FN_KERNEL_REM_PIO2, sp + 24, yp, (u32)e0, nx, 2u, IPIO2);
        ctx->lr = 0x8034AC58u;
        if ((s32)hx < 0) {
            n = -n;
            stfd_at(ctx, yp, fneg(lfd_at(ctx, yp)));
            stfd_at(ctx, yp + Y1_OFFSET, fneg(lfd_at(ctx, yp + Y1_OFFSET)));
        }
    }
    ctx->gpr[3] = (u32)n;
    ctx->gpr[31] = s31; ctx->gpr[30] = s30;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 96);
}

/* sin / cos / tan share the shape: |x| <= pi/4 straight to the kernel; Inf / NaN -> x - x; otherwise reduce and
 * pick the kernel by the quadrant n & 3. y[0], y[1] live at sp+16 / sp+24 of their 32-byte frame. */
typedef enum { TRIG_COS, TRIG_SIN, TRIG_TAN } Trig;
static void trig(CPUState* ctx, Trig which, u32 self)
{
    const f64 x = ctx->fpr[1];
    const u32 lr0 = ctx->lr;
    const u32 sp = port_frame_enter(ctx, 32);
    stfd_at(ctx, sp + STK_X_SPILL, x);
    const u32 ix = hi_word(x) & 0x7FFFFFFFu;
    ctx->gpr[3] = ix;
    const u32 ret = self + (which == TRIG_COS ? 0x30u : 0x34u);   /* the return address of the short-path bl */
    f64 r;
    if (ix <= 0x3FE921FBu) {                                 /* |x| <= pi/4 */
        if (which == TRIG_COS) r = call_d(ctx, FN_K_COS, x, K(ctx, POOL_ZERO_COS_Y), ix, ret);
        else if (which == TRIG_SIN) r = call_d(ctx, FN_K_SIN, x, K(ctx, POOL_ZERO_SIN_Y), 0, ret);
        else r = call_d(ctx, FN_K_TAN, x, K(ctx, POOL_ZERO_TAN_Y), 1, ret);
    } else if (ix >= 0x7FF00000u) {                          /* Inf / NaN */
        r = x - x;
    } else {
        ctx->fpr[1] = x;
        const s32 n = (s32)guest_call(ctx, FN_REM_PIO2, sp + STK_Y0);
        ctx->lr = self + (which == TRIG_COS ? 0x50u : 0x54u);
        const f64 y0 = lfd_at(ctx, sp + STK_Y0), y1 = lfd_at(ctx, sp + STK_Y1);
        const u32 q = (u32)n & 3u;
        if (which == TRIG_TAN) {
            const u32 k = 1u - (((u32)n & 1u) << 1);         /* 1: tan, -1: -1/tan */
            r = call_d(ctx, FN_K_TAN, y0, y1, k, self + 0x68u);
        } else if (which == TRIG_COS) {
            if (q == 0) r = call_d(ctx, FN_K_COS, y0, y1, ctx->gpr[3], self + 0x84u);
            else if (q == 1) r = fneg(call_d(ctx, FN_K_SIN, y0, y1, 1, self + 0x98u));
            else if (q == 2) r = fneg(call_d(ctx, FN_K_COS, y0, y1, ctx->gpr[3], self + 0xACu));
            else r = call_d(ctx, FN_K_SIN, y0, y1, 1, self + 0xC4u);
        } else {
            if (q == 0) r = call_d(ctx, FN_K_SIN, y0, y1, 1, self + 0x8Cu);
            else if (q == 1) r = call_d(ctx, FN_K_COS, y0, y1, ctx->gpr[3], self + 0x9Cu);
            else if (q == 2) r = fneg(call_d(ctx, FN_K_SIN, y0, y1, 1, self + 0xB0u));
            else r = fneg(call_d(ctx, FN_K_COS, y0, y1, ctx->gpr[3], self + 0xC4u));
        }
        (void)q;
    }
    set_fpr_ps0(ctx, r);
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 32);
}

/** cos(x) - fdlibm s_cos.c. Original 0x8034C1FC. */
void port_cos(CPUState* ctx) { trig(ctx, TRIG_COS, 0x8034C1FCu); }
/** sin(x) - fdlibm s_sin.c. Original 0x8034C8E8. */
void port_sin(CPUState* ctx) { trig(ctx, TRIG_SIN, 0x8034C8E8u); }
/** tan(x) - fdlibm s_tan.c. Original 0x8034C9C0. */
void port_tan(CPUState* ctx) { trig(ctx, TRIG_TAN, 0x8034C9C0u); }

/* the float wrappers: (float)f(x) through a 16-byte frame */
static void float_wrap(CPUState* ctx, u32 fn, u32 ret)
{
    const u32 lr0 = ctx->lr;
    port_frame_enter(ctx, 16);
    guest_call(ctx, fn, ctx->gpr[3]);
    ctx->lr = ret;
    const f64 r = (f64)(f32)ctx->fpr[1];                     /* frsp */
    ctx->fpr[1] = r; ctx->ps1[1] = r;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 16);
}
/** tanf(x) = (float)tan(x). Original 0x8034CAD8. */
void port_tanf(CPUState* ctx) { float_wrap(ctx, FN_TAN, 0x8034CAE8u); }
/** sinf(x) = (float)sin(x). Original 0x8034CAFC. */
void port_sinf(CPUState* ctx) { float_wrap(ctx, FN_SIN, 0x8034CB0Cu); }
/** cosf(x) = (float)cos(x). Original 0x8034CB20. */
void port_cosf(CPUState* ctx) { float_wrap(ctx, FN_COS, 0x8034CB30u); }
