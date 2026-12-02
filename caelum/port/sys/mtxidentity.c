/* mtx1 - the Dolphin SDK matrix / vector library (MTX*, VEC*, 0x8031EC78..0x8031F9A8) as ports, 2026-11-22.
 *
 * The SDK writes these in hand-scheduled paired-single assembly (PSMTX*, PSVEC*). Every 3D draw goes through them
 * (MTXConcat alone runs some 12 million times in a two-minute battle), so they must match the recompiled originals
 * BIT FOR BIT. Each port is therefore written one helper call per original instruction - the helpers below are the
 * recompiler's own float semantics (DolRecomp backend/emitter.c), named after the instruction - and each function
 * carries its formula in the comment above it. The FLOAT RULES of render/ninja.c apply:
 *   - a paired-single multiply / add rounds to single after EACH step; ps_madd = multiply, round, add, round (not
 *     fused); ps_madds0 / ps_sum are one C expression exactly as the recompiler writes them; operand order kept (the
 *     NaN payload of an x86 add is its first operand's);
 *   - a scalar single op (fadds, fmuls, fdivs) computes in double and rounds once; fnmsubs / fmadds are the fused
 *     ppc_fma; fres / frsqrte are the core's estimates (ppc_fres / ppc_frsqrte, which also keep FPSCR the same);
 *   - a paired-single store writes 0 for a denormal; a paired-single load reads plain floats - GQR0 must be 0
 *     (the game never changes it); if it is not, the original runs instead.
 * Volatile registers (f0-f13 both halves, r0, r5, r6, ctr, the stack words) are left exactly as the original leaves
 * them: callers are compiled code, but the matrix stack users in render/ninja.c were proven with whole-battle GPU
 * A/B runs that way, so these follow the same rule. Matrices are 3x4 (Mtx, 0x30 bytes) unless named Mtx44 (0x40).
 * Memory goes through mem_read32 / mem_write32: the Ninja matrix stack lives in the locked-cache scratchpad
 * (0xE0000000), outside port.h's g_* range (PORT_BRIEF.md lesson 8).
 *
 *   0x8031EC78 MTXIdentity          0x8031ECA4 MTXCopy             0x8031ECD8 MTXConcat         0x8031EDA4 MTXTranspose
 *   0x8031EDF4 MTXInverse           0x8031EEEC MTXRotRad           0x8031EF5C MTXRotTrig        0x8031F00C __MTXRotAxisRadInternal
 *   0x8031F0BC MTXRotAxisRad        0x8031F12C MTXTrans            0x8031F160 MTXScale          0x8031F22C MTXLookAt
 *   0x8031F3B8 MTXLightFrustum      0x8031F44C MTXLightPerspective 0x8031F518 MTXMultVec        0x8031F56C MTXMultVecArray
 *   0x8031F5F8 MTXMultVecSR         0x8031F64C MTXMultVecArraySR   0x8031F6D4 MTXFrustum        0x8031F770 MTXPerspective
 *   0x8031F840 MTXOrtho             0x8031F8D8 VECNormalize        0x8031F91C VECCrossProduct   0x8031F958 VECDistance
 * (0x8031F188 MTXQuat is ported in render/ninja.c.)
 */
#include "port.h"

/* ---- the float constant pool (r2-relative; PAL addresses) ---- */
#define K_ONE           (GUEST_R2 - 10928u)   /* 1.0 */
#define K_ZERO          (GUEST_R2 - 10924u)   /* 0.0 */
#define K_HALF          (GUEST_R2 - 10920u)   /* 0.5 */
#define K_THREE         (GUEST_R2 - 10916u)   /* 3.0 */
#define K_TWO           (GUEST_R2 - 10912u)   /* 2.0 */
#define K_MINUS_ONE     (GUEST_R2 - 10908u)   /* -1.0 */
#define K_DEG_TO_RAD    (GUEST_R2 - 10904u)   /* pi / 180 */
#define K_ONE_B         (GUEST_R2 - 10896u)   /* 1.0  (mtx44.c's own copies) */
#define K_TWO_B         (GUEST_R2 - 10892u)   /* 2.0 */
#define K_ZERO_B        (GUEST_R2 - 10888u)   /* 0.0 */
#define K_MINUS_ONE_B   (GUEST_R2 - 10884u)   /* -1.0 */
#define K_HALF_B        (GUEST_R2 - 10880u)   /* 0.5 */
#define K_DEG_TO_RAD_B  (GUEST_R2 - 10876u)   /* pi / 180 */
#define K_HALF_C        (GUEST_R2 - 10872u)   /* 0.5  (vec.c's) */
#define K_THREE_C       (GUEST_R2 - 10868u)   /* 3.0 */

/* the C library math the SDK calls (MSL, still recompiled) */
enum { FN_SINF = 0x8034CAFCu, FN_COSF = 0x8034CB20u, FN_TANF = 0x8034CAD8u };
enum { FN_MTXROTTRIG = 0x8031EF5Cu, FN_MTXROTAXISINTERNAL = 0x8031F00Cu, FN_VECNORMALIZE = 0x8031F8D8u,
       FN_VECCROSSPRODUCT = 0x8031F91Cu,
       FN_VECDISTANCE = 0x8031F958u };

/* byte offset of a matrix element: row r, column c = 16 r + 4 c (Mtx 3x4 uses rows 0-2, Mtx44 rows 0-3; element 0,0 is offset 0) */
enum {
    MTX_R0C1 = 4, MTX_R0C2 = 8, MTX_R0C3 = 12, MTX_R1C0 = 16,
    MTX_R1C1 = 20, MTX_R1C2 = 24, MTX_R1C3 = 28, MTX_R2C0 = 32,
    MTX_R2C1 = 36, MTX_R2C2 = 40, MTX_R2C3 = 44, MTX_R3C0 = 48,
    MTX_R3C1 = 52, MTX_R3C2 = 56, MTX_R3C3 = 60
};
/* byte offset of a vector component (Vec = x, y, z floats) */
enum { VEC_Y = 4, VEC_Z = 8 };
/* MTXLookAt locals on its 80-byte frame: look (= camPos - target), right and up vectors; x is the base, y / z follow */
enum { STK_LOOK = 48, STK_LOOK_Y = 52, STK_LOOK_Z = 56, STK_RIGHT = 36, STK_RIGHT_Y = 40, STK_RIGHT_Z = 44,
       STK_UP = 24, STK_UP_Y = 28, STK_UP_Z = 32 };
/* MTXLightFrustum: the stack argument transT (caller r1 + 8, seen through the 48-byte frame) */
enum { STK_ARG_TRANS_T = 56 };

/* ---- the recompiler's float semantics, one helper per instruction (d = destination register) ---- */
static inline f32 bits_f32(u32 u) { union { u32 u; f32 f; } x = { u }; return x.f; }
static inline u32 f32_bits(f32 f) { union { f32 f; u32 u; } x = { f }; return x.u; }
static inline f64 bits_f64(u64 u) { union { u64 u; f64 d; } x = { u }; return x.d; }
static inline u64 f64_bits(f64 d) { union { f64 d; u64 u; } x = { d }; return x.u; }
static inline void setp(CPUState* ctx, u32 d, f32 p0, f32 p1) { ctx->fpr[d] = (f64)p0; ctx->ps1[d] = (f64)p1; }
static inline void sets(CPUState* ctx, u32 d, f64 v) { ctx->fpr[d] = v; ctx->ps1[d] = v; }   /* scalar single op */
#define A0 ((f32)ctx->fpr[a])
#define A1 ((f32)ctx->ps1[a])
#define B0 ((f32)ctx->fpr[b])
#define B1 ((f32)ctx->ps1[b])
#define C0 ((f32)ctx->fpr[c])
#define C1 ((f32)ctx->ps1[c])

/* psq_l / psq_st with GQR0 = plain floats (w = 1: one float, the other half 1.0 / not stored) */
static inline void psq_l(CPUState* ctx, u32 d, u32 ea, int w) {
    const f32 p0 = bits_f32(mem_read32(ctx, ea));
    const f32 p1 = w ? 1.0f : bits_f32(mem_read32(ctx, ea + 4));
    setp(ctx, d, p0, p1);
}
static inline void st_ps(CPUState* ctx, u32 ea, f64 v) {
    u32 u = f32_bits((f32)v);
    if ((u & 0x7F800000u) == 0 && (u & 0x007FFFFFu) != 0) u = 0;    /* a denormal stores as 0 */
    mem_write32(ctx, ea, u);
}
static inline void psq_st(CPUState* ctx, u32 s, u32 ea, int w) {
    st_ps(ctx, ea, ctx->fpr[s]);
    if (!w) st_ps(ctx, ea + 4, ctx->ps1[s]);
}
static inline void lfs(CPUState* ctx, u32 d, u32 ea) { sets(ctx, d, (f64)bits_f32(mem_read32(ctx, ea))); }
static inline void stfs(CPUState* ctx, u32 s, u32 ea) { mem_write32(ctx, ea, f32_bits((f32)ctx->fpr[s])); }
static inline void lfd(CPUState* ctx, u32 d, u32 ea) {
    ctx->fpr[d] = bits_f64(((u64)mem_read32(ctx, ea) << 32) | mem_read32(ctx, ea + 4));
}
static inline void stfd(CPUState* ctx, u32 s, u32 ea) {
    const u64 u = f64_bits(ctx->fpr[s]);
    mem_write32(ctx, ea, (u32)(u >> 32));
    mem_write32(ctx, ea + 4, (u32)u);
}

/* paired-single arithmetic: both halves computed before either is written (d may be a source) */
static inline void ps_add(CPUState* ctx, u32 d, u32 a, u32 b) { setp(ctx, d, A0 + B0, A1 + B1); }
static inline void ps_sub(CPUState* ctx, u32 d, u32 a, u32 b) { setp(ctx, d, A0 - B0, A1 - B1); }
static inline void ps_mul(CPUState* ctx, u32 d, u32 a, u32 c) { setp(ctx, d, A0 * C0, A1 * C1); }
static inline void ps_muls0(CPUState* ctx, u32 d, u32 a, u32 c) { setp(ctx, d, A0 * C0, A1 * C0); }
static inline void ps_muls1(CPUState* ctx, u32 d, u32 a, u32 c) { setp(ctx, d, A0 * C1, A1 * C1); }
static inline void ps_madds0(CPUState* ctx, u32 d, u32 a, u32 c, u32 b) { setp(ctx, d, A0 * C0 + B0, A1 * C0 + B1); }
static inline void ps_madds1(CPUState* ctx, u32 d, u32 a, u32 c, u32 b) { setp(ctx, d, A0 * C1 + B0, A1 * C1 + B1); }
static inline void ps_madd(CPUState* ctx, u32 d, u32 a, u32 c, u32 b) {   /* a*c rounded, + b rounded */
    f32 p0 = A0 * C0, p1 = A1 * C1;
    p0 += B0; p1 += B1;
    setp(ctx, d, p0, p1);
}
static inline void ps_msub(CPUState* ctx, u32 d, u32 a, u32 c, u32 b) {
    f32 p0 = A0 * C0, p1 = A1 * C1;
    p0 -= B0; p1 -= B1;
    setp(ctx, d, p0, p1);
}
static inline void ps_nmadd(CPUState* ctx, u32 d, u32 a, u32 c, u32 b) {
    f32 p0 = A0 * C0, p1 = A1 * C1;
    p0 += B0; p1 += B1;
    setp(ctx, d, -p0, -p1);
}
static inline void ps_nmsub(CPUState* ctx, u32 d, u32 a, u32 c, u32 b) {
    f32 p0 = A0 * C0, p1 = A1 * C1;
    p0 -= B0; p1 -= B1;
    setp(ctx, d, -p0, -p1);
}
static inline void ps_sum0(CPUState* ctx, u32 d, u32 a, u32 c, u32 b) { setp(ctx, d, A0 + B1, C1); }
static inline void ps_sum1(CPUState* ctx, u32 d, u32 a, u32 c, u32 b) { setp(ctx, d, C0, A0 + B1); }
static inline void ps_merge00(CPUState* ctx, u32 d, u32 a, u32 b) { setp(ctx, d, A0, B0); }
static inline void ps_merge01(CPUState* ctx, u32 d, u32 a, u32 b) { setp(ctx, d, A0, B1); }
static inline void ps_merge10(CPUState* ctx, u32 d, u32 a, u32 b) { setp(ctx, d, A1, B0); }
static inline void ps_merge11(CPUState* ctx, u32 d, u32 a, u32 b) { setp(ctx, d, A1, B1); }
static inline void ps_neg(CPUState* ctx, u32 d, u32 b) {
    setp(ctx, d, bits_f32(f32_bits(B0) ^ 0x80000000u), bits_f32(f32_bits(B1) ^ 0x80000000u));
}
/* compares set a CR field: 8 less, 4 greater, 2 equal, 1 unordered */
static inline u32 cr_set(CPUState* ctx, u32 crf, u32 bits) {
    const u32 sh = 28u - 4u * crf;
    ctx->cr = (ctx->cr & ~(0xFu << sh)) | (bits << sh);
    return bits;
}
static inline u32 cmp_bits(f64 x, f64 y) { return x < y ? 8u : x > y ? 4u : x == y ? 2u : 1u; }
static inline u32 ps_cmpo0(CPUState* ctx, u32 crf, u32 a, u32 b) { return cr_set(ctx, crf, cmp_bits(A0, B0)); }
static inline u32 fcmpu(CPUState* ctx, u32 crf, u32 a, u32 b) { return cr_set(ctx, crf, cmp_bits(ctx->fpr[a], ctx->fpr[b])); }

/* scalar float ops */
static inline void fadds(CPUState* ctx, u32 d, u32 a, u32 b) { sets(ctx, d, (f64)(f32)(ctx->fpr[a] + ctx->fpr[b])); }
static inline void fsubs(CPUState* ctx, u32 d, u32 a, u32 b) { sets(ctx, d, (f64)(f32)(ctx->fpr[a] - ctx->fpr[b])); }
static inline void fmuls(CPUState* ctx, u32 d, u32 a, u32 c) { sets(ctx, d, (f64)(f32)(ctx->fpr[a] * ctx->fpr[c])); }
static inline void fdivs(CPUState* ctx, u32 d, u32 a, u32 b) { sets(ctx, d, (f64)(f32)(ctx->fpr[a] / ctx->fpr[b])); }
static inline void fmadds(CPUState* ctx, u32 d, u32 a, u32 c, u32 b) {
    f64 r; if (ppc_fma(ctx, ctx->fpr[a], ctx->fpr[c], ctx->fpr[b], true, false, false, &r)) sets(ctx, d, r);
}
static inline void fnmsubs(CPUState* ctx, u32 d, u32 a, u32 c, u32 b) {
    f64 r; if (ppc_fma(ctx, ctx->fpr[a], ctx->fpr[c], ctx->fpr[b], true, true, true, &r)) sets(ctx, d, r);
}
static inline void fres(CPUState* ctx, u32 d, u32 b) { f64 r; if (ppc_fres(ctx, ctx->fpr[b], &r)) sets(ctx, d, r); }
static inline void frsqrte(CPUState* ctx, u32 d, u32 b) { f64 r; if (ppc_frsqrte(ctx, ctx->fpr[b], &r)) ctx->fpr[d] = r; }
static inline void frsp(CPUState* ctx, u32 d, u32 b) { sets(ctx, d, (f64)(f32)ctx->fpr[b]); }
static inline void fneg(CPUState* ctx, u32 d, u32 b) { ctx->fpr[d] = bits_f64(f64_bits(ctx->fpr[b]) ^ 0x8000000000000000ull); }
static inline void fmr(CPUState* ctx, u32 d, u32 b) { ctx->fpr[d] = ctx->fpr[b]; }

/* the stack frame (stwu r1,-n(r1) / addi r1,r1,n) and a call with the registers as they are */
static inline void frame_open(CPUState* ctx, u32* sp, u32 n) {
    const u32 s = ctx->gpr[1] - n;
    mem_write32(ctx, s, ctx->gpr[1]);
    ctx->gpr[1] = s;
    *sp = s;
}
static inline void frame_close(CPUState* ctx, u32* sp, u32 n) { ctx->gpr[1] += n; *sp = ctx->gpr[1]; }
static inline void call(CPUState* ctx, u32 fn, u32 ret) {
    guest_call(ctx, fn, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5], ctx->gpr[6]);
    ctx->lr = ret;                              /* bl leaves LR at the return address */
}

/* the paired-single functions need plain-float GQR0; otherwise run the original (it can scale) */
static inline bool gqr0_ok(CPUState* ctx, u32 self) {
    if (ctx->gqr[0] == 0) return true;
    port_branch("mtx1: GQR0 not float, original ran");
    guest_call_original(ctx, self, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5], ctx->gpr[6]);
    return false;
}

/** MTXIdentity - (m): m = the identity (rows 1 0 0 0 / 0 1 0 0 / 0 0 1 0).
 * Original 0x8031EC78. */
void port_MTXIdentity(CPUState* ctx)
{
    if (!gqr0_ok(ctx, SDK_MTXIdentity)) return;
    u32 sp = ctx->gpr[1]; (void)sp;
    lfs(ctx, 0, K_ZERO);  /* EC78 */
    lfs(ctx, 1, K_ONE);  /* EC7C */
    psq_st(ctx, 0, ctx->gpr[3] + 8, 0);  /* EC80 */
    ps_merge01(ctx, 2, 0, 1);  /* EC84 */
    psq_st(ctx, 0, ctx->gpr[3] + 24, 0);  /* EC88 */
    ps_merge10(ctx, 1, 1, 0);  /* EC8C */
    psq_st(ctx, 0, ctx->gpr[3] + 32, 0);  /* EC90 */
    psq_st(ctx, 2, ctx->gpr[3] + 16, 0);  /* EC94 */
    psq_st(ctx, 1, ctx->gpr[3], 0);  /* EC98 */
    psq_st(ctx, 1, ctx->gpr[3] + 40, 0);  /* EC9C */
}

/** MTXCopy - (src, dst): dst = src (12 floats, pair by pair).
 * Original 0x8031ECA4. */
void port_MTXCopy(CPUState* ctx)
{
    if (!gqr0_ok(ctx, SDK_MTXCopy)) return;
    u32 sp = ctx->gpr[1]; (void)sp;
    psq_l(ctx, 0, ctx->gpr[3], 0);  /* ECA4 */
    psq_st(ctx, 0, ctx->gpr[4], 0);  /* ECA8 */
    psq_l(ctx, 1, ctx->gpr[3] + 8, 0);  /* ECAC */
    psq_st(ctx, 1, ctx->gpr[4] + 8, 0);  /* ECB0 */
    psq_l(ctx, 2, ctx->gpr[3] + 16, 0);  /* ECB4 */
    psq_st(ctx, 2, ctx->gpr[4] + 16, 0);  /* ECB8 */
    psq_l(ctx, 3, ctx->gpr[3] + 24, 0);  /* ECBC */
    psq_st(ctx, 3, ctx->gpr[4] + 24, 0);  /* ECC0 */
    psq_l(ctx, 4, ctx->gpr[3] + 32, 0);  /* ECC4 */
    psq_st(ctx, 4, ctx->gpr[4] + 32, 0);  /* ECC8 */
    psq_l(ctx, 5, ctx->gpr[3] + 40, 0);  /* ECCC */
    psq_st(ctx, 5, ctx->gpr[4] + 40, 0);  /* ECD0 */
}

/** MTXConcat - (a, b, ab): ab = a x b. Each element ab[i][j] = ((a[i][0] b[0][j] + a[i][1] b[1][j]) + a[i][2] b[2][j])
 * + a[i][3] u[j], u = (0, 0, 0, 1) read from 0x8057BB00 (the implicit fourth row of b); rounded after every step.
 * All of a and b is loaded before the first store, so ab may be a or b. f14 / f15 / f31 are saved on a 64-byte frame.
 * Original 0x8031ECD8. */
void port_MTXConcat(CPUState* ctx)
{
    if (!gqr0_ok(ctx, SDK_MTXConcat)) return;
    u32 sp = ctx->gpr[1]; (void)sp;
    frame_open(ctx, &sp, 64);  /* ECD8 */
    psq_l(ctx, 0, ctx->gpr[3], 0);  /* ECDC */
    stfd(ctx, 14, sp + 8);  /* ECE0 */
    psq_l(ctx, 6, ctx->gpr[4], 0);  /* ECE4 */
    /* r6 = 0x8057BB00: the constant vector u = (0, 0, 0, 1), loaded into f31 below */
    ctx->gpr[6] = (u32)(s32)(-32680) << 16;  /* ECE8 */
    psq_l(ctx, 7, ctx->gpr[4] + 8, 0);  /* ECEC */
    stfd(ctx, 15, sp + 16);  /* ECF0 */
    ctx->gpr[6] = ctx->gpr[6] + (u32)(s32)(-17664);  /* ECF4 */
    stfd(ctx, 31, sp + 40);  /* ECF8 */
    psq_l(ctx, 8, ctx->gpr[4] + 16, 0);  /* ECFC */
    /* ab rows 0 and 1: b's rows scaled by a's elements, accumulated column pair by column pair */
    ps_muls0(ctx, 12, 6, 0);  /* ED00 */
    psq_l(ctx, 2, ctx->gpr[3] + 16, 0);  /* ED04 */
    ps_muls0(ctx, 13, 7, 0);  /* ED08 */
    psq_l(ctx, 31, ctx->gpr[6], 0);  /* ED0C */
    ps_muls0(ctx, 14, 6, 2);  /* ED10 */
    psq_l(ctx, 9, ctx->gpr[4] + 24, 0);  /* ED14 */
    ps_muls0(ctx, 15, 7, 2);  /* ED18 */
    psq_l(ctx, 1, ctx->gpr[3] + 8, 0);  /* ED1C */
    ps_madds1(ctx, 12, 8, 0, 12);  /* ED20 */
    psq_l(ctx, 3, ctx->gpr[3] + 24, 0);  /* ED24 */
    ps_madds1(ctx, 14, 8, 2, 14);  /* ED28 */
    psq_l(ctx, 10, ctx->gpr[4] + 32, 0);  /* ED2C */
    ps_madds1(ctx, 13, 9, 0, 13);  /* ED30 */
    psq_l(ctx, 11, ctx->gpr[4] + 40, 0);  /* ED34 */
    ps_madds1(ctx, 15, 9, 2, 15);  /* ED38 */
    psq_l(ctx, 4, ctx->gpr[3] + 32, 0);  /* ED3C */
    psq_l(ctx, 5, ctx->gpr[3] + 40, 0);  /* ED40 */
    ps_madds0(ctx, 12, 10, 1, 12);  /* ED44 */
    ps_madds0(ctx, 13, 11, 1, 13);  /* ED48 */
    ps_madds0(ctx, 14, 10, 3, 14);  /* ED4C */
    ps_madds0(ctx, 15, 11, 3, 15);  /* ED50 */
    psq_st(ctx, 12, ctx->gpr[5], 0);  /* ED54 */
    /* ab row 2 (stored at +32 / +40) */
    ps_muls0(ctx, 2, 6, 4);  /* ED58 */
    ps_madds1(ctx, 13, 31, 1, 13);  /* ED5C */
    ps_muls0(ctx, 0, 7, 4);  /* ED60 */
    psq_st(ctx, 14, ctx->gpr[5] + 16, 0);  /* ED64 */
    ps_madds1(ctx, 15, 31, 3, 15);  /* ED68 */
    psq_st(ctx, 13, ctx->gpr[5] + 8, 0);  /* ED6C */
    ps_madds1(ctx, 2, 8, 4, 2);  /* ED70 */
    ps_madds1(ctx, 0, 9, 4, 0);  /* ED74 */
    ps_madds0(ctx, 2, 10, 5, 2);  /* ED78 */
    /* restore f14, f15, f31 and release the frame */
    lfd(ctx, 14, sp + 8);  /* ED7C */
    psq_st(ctx, 15, ctx->gpr[5] + 24, 0);  /* ED80 */
    ps_madds0(ctx, 0, 11, 5, 0);  /* ED84 */
    psq_st(ctx, 2, ctx->gpr[5] + 32, 0);  /* ED88 */
    ps_madds1(ctx, 0, 31, 5, 0);  /* ED8C */
    lfd(ctx, 15, sp + 16);  /* ED90 */
    psq_st(ctx, 0, ctx->gpr[5] + 40, 0);  /* ED94 */
    lfd(ctx, 31, sp + 40);  /* ED98 */
    frame_close(ctx, &sp, 64);  /* ED9C */
}

/** MTXTranspose - (src, xpose): the 3x3 part transposed, translation 0.
 * Original 0x8031EDA4. */
void port_MTXTranspose(CPUState* ctx)
{
    if (!gqr0_ok(ctx, SDK_MTXTranspose)) return;
    u32 sp = ctx->gpr[1]; (void)sp;
    lfs(ctx, 0, K_ZERO);  /* EDA4 */
    psq_l(ctx, 1, ctx->gpr[3], 0);  /* EDA8 */
    stfs(ctx, 0, ctx->gpr[4] + MTX_R2C3);  /* EDAC */
    psq_l(ctx, 2, ctx->gpr[3] + 16, 0);  /* EDB0 */
    ps_merge00(ctx, 4, 1, 2);  /* EDB4 */
    psq_l(ctx, 3, ctx->gpr[3] + 8, 1);  /* EDB8 */
    ps_merge11(ctx, 5, 1, 2);  /* EDBC */
    psq_l(ctx, 2, ctx->gpr[3] + 24, 1);  /* EDC0 */
    psq_st(ctx, 4, ctx->gpr[4], 0);  /* EDC4 */
    psq_l(ctx, 1, ctx->gpr[3] + 32, 0);  /* EDC8 */
    ps_merge00(ctx, 2, 3, 2);  /* EDCC */
    psq_st(ctx, 5, ctx->gpr[4] + 16, 0);  /* EDD0 */
    ps_merge00(ctx, 4, 1, 0);  /* EDD4 */
    psq_st(ctx, 2, ctx->gpr[4] + 32, 0);  /* EDD8 */
    ps_merge10(ctx, 5, 1, 0);  /* EDDC */
    psq_st(ctx, 4, ctx->gpr[4] + 8, 0);  /* EDE0 */
    lfs(ctx, 3, ctx->gpr[3] + MTX_R2C2);  /* EDE4 */
    psq_st(ctx, 5, ctx->gpr[4] + 24, 0);  /* EDE8 */
    stfs(ctx, 3, ctx->gpr[4] + MTX_R2C2);  /* EDEC */
}

/** MTXInverse - (src, inv) -> 1, or 0 when the determinant is 0 (inv untouched). The 3x3 part is inverted through its
 * cofactors scaled by 1 / det (fres refined by one Newton step: r = 2r - det r^2); the translation is
 * -(inverse 3x3) x the source translation.
 * Original 0x8031EDF4. */
void port_MTXInverse(CPUState* ctx)
{
    if (!gqr0_ok(ctx, SDK_MTXInverse)) return;
    u32 sp = ctx->gpr[1]; (void)sp;
    psq_l(ctx, 0, ctx->gpr[3], 1);  /* EDF4 */
    psq_l(ctx, 1, ctx->gpr[3] + 4, 0);  /* EDF8 */
    psq_l(ctx, 2, ctx->gpr[3] + 16, 1);  /* EDFC */
    ps_merge10(ctx, 6, 1, 0);  /* EE00 */
    psq_l(ctx, 3, ctx->gpr[3] + 20, 0);  /* EE04 */
    psq_l(ctx, 4, ctx->gpr[3] + 32, 1);  /* EE08 */
    ps_merge10(ctx, 7, 3, 2);  /* EE0C */
    psq_l(ctx, 5, ctx->gpr[3] + 36, 0);  /* EE10 */
    ps_mul(ctx, 11, 3, 6);  /* EE14 */
    ps_mul(ctx, 13, 5, 7);  /* EE18 */
    ps_merge10(ctx, 8, 5, 4);  /* EE1C */
    ps_msub(ctx, 11, 1, 7, 11);  /* EE20 */
    ps_mul(ctx, 12, 1, 8);  /* EE24 */
    ps_msub(ctx, 13, 3, 8, 13);  /* EE28 */
    ps_mul(ctx, 10, 3, 4);  /* EE2C */
    ps_msub(ctx, 12, 5, 6, 12);  /* EE30 */
    ps_mul(ctx, 9, 0, 5);  /* EE34 */
    ps_mul(ctx, 8, 1, 2);  /* EE38 */
    ps_sub(ctx, 6, 6, 6);  /* EE3C */
    ps_msub(ctx, 10, 2, 5, 10);  /* EE40 */
    ps_mul(ctx, 7, 0, 13);  /* EE44 */
    ps_msub(ctx, 9, 1, 4, 9);  /* EE48 */
    ps_madd(ctx, 7, 2, 12, 7);  /* EE4C */
    ps_msub(ctx, 8, 0, 3, 8);  /* EE50 */
    ps_madd(ctx, 7, 4, 11, 7);  /* EE54 */
    /* the determinant (f7) against 0: a singular matrix returns 0 and leaves inv untouched */
    ps_cmpo0(ctx, 0, 7, 6);  /* EE58 */
    if (ctx->cr >> 28 & 2u) {   /* bc 4,2: the determinant is 0 (ordered equal) */  /* EE5C */
        ctx->gpr[3] = 0;  /* EE60 */
        return;
    }
    /* f0 = 1 / det: fres plus one Newton step (r = 2r - det r^2) */
    fres(ctx, 0, 7);  /* EE68 */
    ps_add(ctx, 6, 0, 0);  /* EE6C */
    ps_mul(ctx, 5, 0, 0);  /* EE70 */
    ps_nmsub(ctx, 0, 7, 5, 6);  /* EE74 */
    lfs(ctx, 1, ctx->gpr[3] + MTX_R0C3);  /* EE78 */
    /* scale the cofactors by 1 / det and store the inverse 3x3 part */
    ps_muls0(ctx, 13, 13, 0);  /* EE7C */
    lfs(ctx, 2, ctx->gpr[3] + MTX_R1C3);  /* EE80 */
    ps_muls0(ctx, 12, 12, 0);  /* EE84 */
    lfs(ctx, 3, ctx->gpr[3] + MTX_R2C3);  /* EE88 */
    ps_muls0(ctx, 11, 11, 0);  /* EE8C */
    ps_merge00(ctx, 5, 13, 12);  /* EE90 */
    ps_muls0(ctx, 10, 10, 0);  /* EE94 */
    ps_merge11(ctx, 4, 13, 12);  /* EE98 */
    ps_muls0(ctx, 9, 9, 0);  /* EE9C */
    psq_st(ctx, 5, ctx->gpr[4], 0);  /* EEA0 */
    /* inverse translation = -(inverse 3x3) x the source translation */
    ps_mul(ctx, 6, 13, 1);  /* EEA4 */
    psq_st(ctx, 4, ctx->gpr[4] + 16, 0);  /* EEA8 */
    ps_muls0(ctx, 8, 8, 0);  /* EEAC */
    ps_madd(ctx, 6, 12, 2, 6);  /* EEB0 */
    psq_st(ctx, 10, ctx->gpr[4] + 32, 1);  /* EEB4 */
    ps_nmadd(ctx, 6, 11, 3, 6);  /* EEB8 */
    psq_st(ctx, 9, ctx->gpr[4] + 36, 1);  /* EEBC */
    ps_mul(ctx, 7, 10, 1);  /* EEC0 */
    ps_merge00(ctx, 5, 11, 6);  /* EEC4 */
    psq_st(ctx, 8, ctx->gpr[4] + 40, 1);  /* EEC8 */
    ps_merge11(ctx, 4, 11, 6);  /* EECC */
    psq_st(ctx, 5, ctx->gpr[4] + 8, 0);  /* EED0 */
    ps_madd(ctx, 7, 9, 2, 7);  /* EED4 */
    psq_st(ctx, 4, ctx->gpr[4] + 24, 0);  /* EED8 */
    ps_nmadd(ctx, 7, 8, 3, 7);  /* EEDC */
    ctx->gpr[3] = 1;  /* EEE0 */
    psq_st(ctx, 7, ctx->gpr[4] + 44, 1);  /* EEE4 */
}

/** MTXRotRad - (m, axis 'x'/'y'/'z' (either case), rad): m = the rotation by rad about the axis -
 * MTXRotTrig(m, axis, sinf(rad), cosf(rad)); rad stays in f31 across the calls, as in the original.
 * Original 0x8031EEEC. */
void port_MTXRotRad(CPUState* ctx)
{
    u32 sp = ctx->gpr[1]; (void)sp;
    ctx->gpr[0] = ctx->lr;  /* EEEC */
    mem_write32(ctx, sp + 4, ctx->gpr[0]);  /* EEF0 */
    /* frame: save LR, f31 (rad), r30 (m), r31 (axis) */
    frame_open(ctx, &sp, 40);  /* EEF4 */
    stfd(ctx, 31, sp + 32);  /* EEF8 */
    mem_write32(ctx, sp + 28, ctx->gpr[31]);  /* EEFC */
    mem_write32(ctx, sp + 24, ctx->gpr[30]);  /* EF00 */
    fmr(ctx, 31, 1);  /* EF04 */
    ctx->gpr[30] = ctx->gpr[3];  /* EF08 */
    ctx->gpr[31] = ctx->gpr[4];  /* EF0C */
    fmr(ctx, 1, 31);  /* EF10 */
    /* f1 = sinf(rad) */
    call(ctx, FN_SINF, 0x8031EF18u);  /* EF14 */
    fmr(ctx, 0, 1);  /* EF18 */
    fmr(ctx, 1, 31);  /* EF1C */
    fmr(ctx, 31, 0);  /* EF20 */
    /* f1 = cosf(rad); f31 keeps sin */
    call(ctx, FN_COSF, 0x8031EF28u);  /* EF24 */
    fmr(ctx, 0, 1);  /* EF28 */
    ctx->gpr[3] = ctx->gpr[30];  /* EF2C */
    fmr(ctx, 1, 31);  /* EF30 */
    ctx->gpr[4] = ctx->gpr[31];  /* EF34 */
    fmr(ctx, 2, 0);  /* EF38 */
    /* MTXRotTrig(m, axis, sin, cos) */
    call(ctx, FN_MTXROTTRIG, 0x8031EF40u);  /* EF3C */
    /* restore and return */
    ctx->gpr[0] = mem_read32(ctx, sp + 44);  /* EF40 */
    lfd(ctx, 31, sp + 32);  /* EF44 */
    ctx->gpr[31] = mem_read32(ctx, sp + 28);  /* EF48 */
    ctx->gpr[30] = mem_read32(ctx, sp + 24);  /* EF4C */
    frame_close(ctx, &sp, 40);  /* EF50 */
    ctx->lr = ctx->gpr[0];  /* EF54 */
}

/** MTXRotTrig - (m, axis, sinA, cosA): m = the rotation about x, y or z given its sine and cosine:
 * x: 1 0 0 / 0 c -s / 0 s c;  y: c 0 s / 0 1 0 / -s 0 c;  z: c -s 0 / s c 0 / 0 0 1 (translation 0).
 * Original 0x8031EF5C. */
void port_MTXRotTrig(CPUState* ctx)
{
    if (!gqr0_ok(ctx, FN_MTXROTTRIG)) return;
    u32 sp = ctx->gpr[1]; (void)sp;
    frsp(ctx, 5, 1);  /* EF5C */
    frsp(ctx, 4, 2);  /* EF60 */
    lfs(ctx, 0, K_ZERO);  /* EF64 */
    lfs(ctx, 1, K_ONE);  /* EF68 */
    ctx->gpr[0] = ctx->gpr[4] | 0x0020u;  /* EF6C */
    ps_neg(ctx, 2, 5);  /* EF70 */
    switch (ctx->gpr[0]) {   /* cmplwi r0, x / y / z (the axis | 0x20: lower case) */  /* EF74..EF8C */
    case 'x': cr_set(ctx, 0, 2);  /* 'x' */
    psq_st(ctx, 1, ctx->gpr[3], 1);  /* EF90 */
    psq_st(ctx, 0, ctx->gpr[3] + 4, 0);  /* EF94 */
    ps_merge00(ctx, 3, 5, 4);  /* EF98 */
    psq_st(ctx, 0, ctx->gpr[3] + 12, 0);  /* EF9C */
    ps_merge00(ctx, 1, 4, 2);  /* EFA0 */
    psq_st(ctx, 0, ctx->gpr[3] + 28, 0);  /* EFA4 */
    psq_st(ctx, 0, ctx->gpr[3] + 44, 1);  /* EFA8 */
    psq_st(ctx, 3, ctx->gpr[3] + 36, 0);  /* EFAC */
    psq_st(ctx, 1, ctx->gpr[3] + 20, 0);  /* EFB0 */
        break;
    case 'y': cr_set(ctx, 0, 2);  /* 'y' */
    ps_merge00(ctx, 3, 4, 0);  /* EFB8 */
    ps_merge00(ctx, 1, 0, 1);  /* EFBC */
    psq_st(ctx, 0, ctx->gpr[3] + 24, 0);  /* EFC0 */
    psq_st(ctx, 3, ctx->gpr[3], 0);  /* EFC4 */
    ps_merge00(ctx, 2, 2, 0);  /* EFC8 */
    ps_merge00(ctx, 0, 5, 0);  /* EFCC */
    psq_st(ctx, 3, ctx->gpr[3] + 40, 0);  /* EFD0 */
    psq_st(ctx, 1, ctx->gpr[3] + 16, 0);  /* EFD4 */
    psq_st(ctx, 0, ctx->gpr[3] + 8, 0);  /* EFD8 */
    psq_st(ctx, 2, ctx->gpr[3] + 32, 0);  /* EFDC */
        break;
    case 'z': cr_set(ctx, 0, 2);  /* 'z' */
    psq_st(ctx, 0, ctx->gpr[3] + 8, 0);  /* EFE4 */
    ps_merge00(ctx, 3, 5, 4);  /* EFE8 */
    ps_merge00(ctx, 2, 4, 2);  /* EFEC */
    psq_st(ctx, 0, ctx->gpr[3] + 24, 0);  /* EFF0 */
    psq_st(ctx, 0, ctx->gpr[3] + 32, 0);  /* EFF4 */
    ps_merge00(ctx, 1, 1, 0);  /* EFF8 */
    psq_st(ctx, 3, ctx->gpr[3] + 16, 0);  /* EFFC */
    psq_st(ctx, 2, ctx->gpr[3], 0);  /* F000 */
    psq_st(ctx, 1, ctx->gpr[3] + 40, 0);  /* F004 */
        break;
    default: cr_set(ctx, 0, ctx->gpr[0] < 'z' ? 8u : 4u);   /* any other axis: m untouched */
        break;
    }
}

/** __MTXRotAxisRadInternal - (m, axis vector, sinA, cosA): m = the rotation about an arbitrary axis (normalized first by
 * frsqrte + one Newton step), the standard t = 1 - cos form: m = t v v^T + c I + s [v]x, translation 0.
 * Original 0x8031F00C. */
void port_MTXRotAxisRadInternal(CPUState* ctx)
{
    if (!gqr0_ok(ctx, FN_MTXROTAXISINTERNAL)) return;
    u32 sp = ctx->gpr[1]; (void)sp;
    lfs(ctx, 10, K_HALF);  /* F00C */
    lfs(ctx, 9, K_THREE);  /* F010 */
    frsp(ctx, 11, 2);  /* F014 */
    psq_l(ctx, 2, ctx->gpr[4], 0);  /* F018 */
    frsp(ctx, 12, 1);  /* F01C */
    lfs(ctx, 3, ctx->gpr[4] + VEC_Z);  /* F020 */
    ps_mul(ctx, 4, 2, 2);  /* F024 */
    fadds(ctx, 8, 10, 10);  /* F028 */
    ps_madd(ctx, 5, 3, 3, 4);  /* F02C */
    fsubs(ctx, 1, 10, 10);  /* F030 */
    ps_sum0(ctx, 6, 5, 3, 4);  /* F034 */
    fsubs(ctx, 0, 8, 11);  /* F038 */
    frsqrte(ctx, 7, 6);  /* F03C */
    fmuls(ctx, 4, 7, 7);  /* F040 */
    fmuls(ctx, 5, 7, 10);  /* F044 */
    fnmsubs(ctx, 4, 4, 6, 9);  /* F048 */
    fmuls(ctx, 7, 4, 5);  /* F04C */
    ps_merge00(ctx, 11, 11, 11);  /* F050 */
    ps_muls0(ctx, 2, 2, 7);  /* F054 */
    ps_muls0(ctx, 3, 3, 7);  /* F058 */
    ps_muls0(ctx, 6, 2, 0);  /* F05C */
    ps_muls0(ctx, 10, 2, 12);  /* F060 */
    ps_muls0(ctx, 7, 3, 0);  /* F064 */
    ps_muls1(ctx, 5, 6, 2);  /* F068 */
    ps_muls0(ctx, 4, 6, 2);  /* F06C */
    ps_muls0(ctx, 6, 6, 3);  /* F070 */
    fnmsubs(ctx, 0, 3, 12, 5);  /* F074 */
    fmadds(ctx, 8, 3, 12, 5);  /* F078 */
    ps_neg(ctx, 2, 10);  /* F07C */
    ps_sum0(ctx, 9, 6, 1, 10);  /* F080 */
    ps_sum0(ctx, 4, 4, 0, 11);  /* F084 */
    ps_sum1(ctx, 5, 11, 8, 5);  /* F088 */
    ps_sum0(ctx, 0, 2, 1, 6);  /* F08C */
    psq_st(ctx, 9, ctx->gpr[3] + 8, 0);  /* F090 */
    ps_sum0(ctx, 2, 6, 6, 2);  /* F094 */
    psq_st(ctx, 4, ctx->gpr[3], 0);  /* F098 */
    ps_muls0(ctx, 7, 7, 3);  /* F09C */
    psq_st(ctx, 5, ctx->gpr[3] + 16, 0);  /* F0A0 */
    ps_sum1(ctx, 6, 10, 2, 6);  /* F0A4 */
    psq_st(ctx, 0, ctx->gpr[3] + 24, 0);  /* F0A8 */
    ps_sum0(ctx, 7, 7, 1, 11);  /* F0AC */
    psq_st(ctx, 6, ctx->gpr[3] + 32, 0);  /* F0B0 */
    psq_st(ctx, 7, ctx->gpr[3] + 40, 0);  /* F0B4 */
}

/** MTXRotAxisRad - (m, axis vector, rad): __MTXRotAxisRadInternal(m, axis, sinf(rad), cosf(rad)).
 * Original 0x8031F0BC. */
void port_MTXRotAxisRad(CPUState* ctx)
{
    u32 sp = ctx->gpr[1]; (void)sp;
    ctx->gpr[0] = ctx->lr;  /* F0BC */
    mem_write32(ctx, sp + 4, ctx->gpr[0]);  /* F0C0 */
    /* frame: save LR, f31 (rad), r30 (m), r31 (axis) */
    frame_open(ctx, &sp, 40);  /* F0C4 */
    stfd(ctx, 31, sp + 32);  /* F0C8 */
    mem_write32(ctx, sp + 28, ctx->gpr[31]);  /* F0CC */
    mem_write32(ctx, sp + 24, ctx->gpr[30]);  /* F0D0 */
    fmr(ctx, 31, 1);  /* F0D4 */
    ctx->gpr[30] = ctx->gpr[3];  /* F0D8 */
    ctx->gpr[31] = ctx->gpr[4];  /* F0DC */
    fmr(ctx, 1, 31);  /* F0E0 */
    /* f1 = sinf(rad) */
    call(ctx, FN_SINF, 0x8031F0E8u);  /* F0E4 */
    fmr(ctx, 0, 1);  /* F0E8 */
    fmr(ctx, 1, 31);  /* F0EC */
    fmr(ctx, 31, 0);  /* F0F0 */
    /* f1 = cosf(rad); f31 keeps sin */
    call(ctx, FN_COSF, 0x8031F0F8u);  /* F0F4 */
    fmr(ctx, 0, 1);  /* F0F8 */
    ctx->gpr[3] = ctx->gpr[30];  /* F0FC */
    fmr(ctx, 1, 31);  /* F100 */
    ctx->gpr[4] = ctx->gpr[31];  /* F104 */
    fmr(ctx, 2, 0);  /* F108 */
    /* __MTXRotAxisRadInternal(m, axis, sin, cos) */
    call(ctx, FN_MTXROTAXISINTERNAL, 0x8031F110u);  /* F10C */
    /* restore and return */
    ctx->gpr[0] = mem_read32(ctx, sp + 44);  /* F110 */
    lfd(ctx, 31, sp + 32);  /* F114 */
    ctx->gpr[31] = mem_read32(ctx, sp + 28);  /* F118 */
    ctx->gpr[30] = mem_read32(ctx, sp + 24);  /* F11C */
    frame_close(ctx, &sp, 40);  /* F120 */
    ctx->lr = ctx->gpr[0];  /* F124 */
}

/** MTXTrans - (m, x, y, z): m = the translation by (x, y, z) (identity 3x3).
 * Original 0x8031F12C. */
void port_MTXTrans(CPUState* ctx)
{
    if (!gqr0_ok(ctx, SDK_MTXTrans)) return;
    u32 sp = ctx->gpr[1]; (void)sp;
    lfs(ctx, 0, K_ZERO);  /* F12C */
    lfs(ctx, 4, K_ONE);  /* F130 */
    stfs(ctx, 1, ctx->gpr[3] + MTX_R0C3);  /* F134 */
    stfs(ctx, 2, ctx->gpr[3] + MTX_R1C3);  /* F138 */
    psq_st(ctx, 0, ctx->gpr[3] + 4, 0);  /* F13C */
    psq_st(ctx, 0, ctx->gpr[3] + 32, 0);  /* F140 */
    stfs(ctx, 0, ctx->gpr[3] + MTX_R1C0);  /* F144 */
    stfs(ctx, 4, ctx->gpr[3] + MTX_R1C1);  /* F148 */
    stfs(ctx, 0, ctx->gpr[3] + MTX_R1C2);  /* F14C */
    stfs(ctx, 4, ctx->gpr[3] + MTX_R2C2);  /* F150 */
    stfs(ctx, 3, ctx->gpr[3] + MTX_R2C3);  /* F154 */
    stfs(ctx, 4, ctx->gpr[3]);  /* F158 */
}

/** MTXScale - (m, x, y, z): m = the scale diag(x, y, z), translation 0.
 * Original 0x8031F160. */
void port_MTXScale(CPUState* ctx)
{
    if (!gqr0_ok(ctx, SDK_MTXScale)) return;
    u32 sp = ctx->gpr[1]; (void)sp;
    lfs(ctx, 0, K_ZERO);  /* F160 */
    stfs(ctx, 1, ctx->gpr[3]);  /* F164 */
    psq_st(ctx, 0, ctx->gpr[3] + 4, 0);  /* F168 */
    psq_st(ctx, 0, ctx->gpr[3] + 12, 0);  /* F16C */
    stfs(ctx, 2, ctx->gpr[3] + MTX_R1C1);  /* F170 */
    psq_st(ctx, 0, ctx->gpr[3] + 24, 0);  /* F174 */
    psq_st(ctx, 0, ctx->gpr[3] + 32, 0);  /* F178 */
    stfs(ctx, 3, ctx->gpr[3] + MTX_R2C2);  /* F17C */
    stfs(ctx, 0, ctx->gpr[3] + MTX_R2C3);  /* F180 */
}

/** MTXLookAt - (m, camPos, camUp, target): the view matrix - look = normalize(camPos - target), right =
 * normalize(camUp x look), up = look x right; rows right / up / look, each with translation -(row . camPos).
 * The three vectors are locals on its 80-byte frame (VECNormalize / VECCrossProduct take their addresses).
 * Original 0x8031F22C. */
void port_MTXLookAt(CPUState* ctx)
{
    u32 sp = ctx->gpr[1]; (void)sp;
    ctx->gpr[0] = ctx->lr;  /* F22C */
    mem_write32(ctx, sp + 4, ctx->gpr[0]);  /* F230 */
    /* frame: save LR, r29 (m), r30 (camPos), r31 (camUp) */
    frame_open(ctx, &sp, 80);  /* F234 */
    mem_write32(ctx, sp + 76, ctx->gpr[31]);  /* F238 */
    mem_write32(ctx, sp + 72, ctx->gpr[30]);  /* F23C */
    mem_write32(ctx, sp + 68, ctx->gpr[29]);  /* F240 */
    ctx->gpr[29] = ctx->gpr[3];  /* F244 */
    ctx->gpr[30] = ctx->gpr[4];  /* F248 */
    ctx->gpr[31] = ctx->gpr[5];  /* F24C */
    /* look = camPos - target, component by component (r3 / r4 = &look) */
    lfs(ctx, 1, ctx->gpr[30]);  /* F250 */
    ctx->gpr[3] = ctx->gpr[1] + (u32)(s32)(STK_LOOK);  /* F254 */
    lfs(ctx, 0, ctx->gpr[6]);  /* F258 */
    ctx->gpr[4] = ctx->gpr[3];  /* F25C */
    fsubs(ctx, 0, 1, 0);  /* F260 */
    stfs(ctx, 0, sp + STK_LOOK);  /* F264 */
    lfs(ctx, 1, ctx->gpr[30] + VEC_Y);  /* F268 */
    lfs(ctx, 0, ctx->gpr[6] + VEC_Y);  /* F26C */
    fsubs(ctx, 0, 1, 0);  /* F270 */
    stfs(ctx, 0, sp + STK_LOOK_Y);  /* F274 */
    lfs(ctx, 1, ctx->gpr[30] + VEC_Z);  /* F278 */
    lfs(ctx, 0, ctx->gpr[6] + VEC_Z);  /* F27C */
    fsubs(ctx, 0, 1, 0);  /* F280 */
    stfs(ctx, 0, sp + STK_LOOK_Z);  /* F284 */
    /* VECNormalize(look, look) */
    call(ctx, FN_VECNORMALIZE, 0x8031F28Cu);  /* F288 */
    ctx->gpr[3] = ctx->gpr[31];  /* F28C */
    ctx->gpr[4] = ctx->gpr[1] + (u32)(s32)(STK_LOOK);  /* F290 */
    ctx->gpr[5] = ctx->gpr[1] + (u32)(s32)(STK_RIGHT);  /* F294 */
    /* right = camUp x look */
    call(ctx, FN_VECCROSSPRODUCT, 0x8031F29Cu);  /* F298 */
    ctx->gpr[3] = ctx->gpr[1] + (u32)(s32)(STK_RIGHT);  /* F29C */
    ctx->gpr[4] = ctx->gpr[3];  /* F2A0 */
    /* VECNormalize(right, right) */
    call(ctx, FN_VECNORMALIZE, 0x8031F2A8u);  /* F2A4 */
    ctx->gpr[3] = ctx->gpr[1] + (u32)(s32)(STK_LOOK);  /* F2A8 */
    ctx->gpr[4] = ctx->gpr[1] + (u32)(s32)(STK_RIGHT);  /* F2AC */
    ctx->gpr[5] = ctx->gpr[1] + (u32)(s32)(STK_UP);  /* F2B0 */
    /* up = look x right */
    call(ctx, FN_VECCROSSPRODUCT, 0x8031F2B8u);  /* F2B4 */
    /* row 0 of m = right, translation -(right . camPos) */
    lfs(ctx, 0, sp + STK_RIGHT);  /* F2B8 */
    stfs(ctx, 0, ctx->gpr[29]);  /* F2BC */
    lfs(ctx, 0, sp + STK_RIGHT_Y);  /* F2C0 */
    stfs(ctx, 0, ctx->gpr[29] + MTX_R0C1);  /* F2C4 */
    lfs(ctx, 0, sp + STK_RIGHT_Z);  /* F2C8 */
    stfs(ctx, 0, ctx->gpr[29] + MTX_R0C2);  /* F2CC */
    lfs(ctx, 3, ctx->gpr[30]);  /* F2D0 */
    lfs(ctx, 2, sp + STK_RIGHT);  /* F2D4 */
    lfs(ctx, 1, ctx->gpr[30] + VEC_Y);  /* F2D8 */
    lfs(ctx, 0, sp + STK_RIGHT_Y);  /* F2DC */
    fmuls(ctx, 2, 3, 2);  /* F2E0 */
    lfs(ctx, 3, ctx->gpr[30] + VEC_Z);  /* F2E4 */
    fmuls(ctx, 0, 1, 0);  /* F2E8 */
    lfs(ctx, 1, sp + STK_RIGHT_Z);  /* F2EC */
    fmuls(ctx, 1, 3, 1);  /* F2F0 */
    fadds(ctx, 0, 2, 0);  /* F2F4 */
    fadds(ctx, 0, 1, 0);  /* F2F8 */
    fneg(ctx, 0, 0);  /* F2FC */
    stfs(ctx, 0, ctx->gpr[29] + MTX_R0C3);  /* F300 */
    /* row 1 of m = up, translation -(up . camPos) */
    lfs(ctx, 0, sp + STK_UP);  /* F304 */
    stfs(ctx, 0, ctx->gpr[29] + MTX_R1C0);  /* F308 */
    lfs(ctx, 0, sp + STK_UP_Y);  /* F30C */
    stfs(ctx, 0, ctx->gpr[29] + MTX_R1C1);  /* F310 */
    lfs(ctx, 0, sp + STK_UP_Z);  /* F314 */
    stfs(ctx, 0, ctx->gpr[29] + MTX_R1C2);  /* F318 */
    lfs(ctx, 3, ctx->gpr[30]);  /* F31C */
    lfs(ctx, 2, sp + STK_UP);  /* F320 */
    lfs(ctx, 1, ctx->gpr[30] + VEC_Y);  /* F324 */
    lfs(ctx, 0, sp + STK_UP_Y);  /* F328 */
    fmuls(ctx, 2, 3, 2);  /* F32C */
    lfs(ctx, 3, ctx->gpr[30] + VEC_Z);  /* F330 */
    fmuls(ctx, 0, 1, 0);  /* F334 */
    lfs(ctx, 1, sp + STK_UP_Z);  /* F338 */
    fmuls(ctx, 1, 3, 1);  /* F33C */
    fadds(ctx, 0, 2, 0);  /* F340 */
    fadds(ctx, 0, 1, 0);  /* F344 */
    fneg(ctx, 0, 0);  /* F348 */
    stfs(ctx, 0, ctx->gpr[29] + MTX_R1C3);  /* F34C */
    /* row 2 of m = look, translation -(look . camPos) */
    lfs(ctx, 0, sp + STK_LOOK);  /* F350 */
    stfs(ctx, 0, ctx->gpr[29] + MTX_R2C0);  /* F354 */
    lfs(ctx, 0, sp + STK_LOOK_Y);  /* F358 */
    stfs(ctx, 0, ctx->gpr[29] + MTX_R2C1);  /* F35C */
    lfs(ctx, 0, sp + STK_LOOK_Z);  /* F360 */
    stfs(ctx, 0, ctx->gpr[29] + MTX_R2C2);  /* F364 */
    lfs(ctx, 3, ctx->gpr[30]);  /* F368 */
    lfs(ctx, 2, sp + STK_LOOK);  /* F36C */
    lfs(ctx, 1, ctx->gpr[30] + VEC_Y);  /* F370 */
    lfs(ctx, 0, sp + STK_LOOK_Y);  /* F374 */
    fmuls(ctx, 2, 3, 2);  /* F378 */
    lfs(ctx, 3, ctx->gpr[30] + VEC_Z);  /* F37C */
    fmuls(ctx, 0, 1, 0);  /* F380 */
    lfs(ctx, 1, sp + STK_LOOK_Z);  /* F384 */
    fmuls(ctx, 1, 3, 1);  /* F388 */
    fadds(ctx, 0, 2, 0);  /* F38C */
    fadds(ctx, 0, 1, 0);  /* F390 */
    fneg(ctx, 0, 0);  /* F394 */
    stfs(ctx, 0, ctx->gpr[29] + MTX_R2C3);  /* F398 */
    /* restore and return */
    ctx->gpr[0] = mem_read32(ctx, sp + 84);  /* F39C */
    ctx->gpr[31] = mem_read32(ctx, sp + 76);  /* F3A0 */
    ctx->gpr[30] = mem_read32(ctx, sp + 72);  /* F3A4 */
    ctx->gpr[29] = mem_read32(ctx, sp + 68);  /* F3A8 */
    frame_close(ctx, &sp, 80);  /* F3AC */
    ctx->lr = ctx->gpr[0];  /* F3B0 */
}

/** MTXLightFrustum - (m, t, b, l, r, n, scaleS, scaleT, transS, transT): the texture projection of a frustum light:
 * row 0: 2n/(r-l) sS, 0, (r+l)/(r-l) sS - tS, 0; row 1: 0, 2n/(t-b) sT, (t+b)/(t-b) sT - tT, 0; row 2: 0, 0, -1, 0.
 * transT is the stack argument (caller r1 + 8).
 * Original 0x8031F3B8. */
void port_MTXLightFrustum(CPUState* ctx)
{
    u32 sp = ctx->gpr[1]; (void)sp;
    frame_open(ctx, &sp, 48);  /* F3B8 */
    /* f12 = transT from the stack; the code below is the formula of the doc comment, step by step */
    lfs(ctx, 12, sp + STK_ARG_TRANS_T);  /* F3BC */
    fsubs(ctx, 10, 4, 3);  /* F3C0 */
    lfs(ctx, 11, K_ONE);  /* F3C4 */
    fsubs(ctx, 0, 1, 2);  /* F3C8 */
    lfs(ctx, 9, K_TWO);  /* F3CC */
    fadds(ctx, 3, 4, 3);  /* F3D0 */
    fdivs(ctx, 10, 11, 10);  /* F3D4 */
    fmuls(ctx, 5, 9, 5);  /* F3D8 */
    fdivs(ctx, 9, 11, 0);  /* F3DC */
    fmuls(ctx, 4, 5, 10);  /* F3E0 */
    fmuls(ctx, 3, 10, 3);  /* F3E4 */
    fadds(ctx, 0, 1, 2);  /* F3E8 */
    fmuls(ctx, 1, 6, 4);  /* F3EC */
    fmuls(ctx, 2, 6, 3);  /* F3F0 */
    fmuls(ctx, 0, 9, 0);  /* F3F4 */
    stfs(ctx, 1, ctx->gpr[3]);  /* F3F8 */
    fmuls(ctx, 1, 5, 9);  /* F3FC */
    fsubs(ctx, 2, 2, 8);  /* F400 */
    lfs(ctx, 3, K_ZERO);  /* F404 */
    fmuls(ctx, 0, 7, 0);  /* F408 */
    stfs(ctx, 3, ctx->gpr[3] + MTX_R0C1);  /* F40C */
    fmuls(ctx, 1, 7, 1);  /* F410 */
    stfs(ctx, 2, ctx->gpr[3] + MTX_R0C2);  /* F414 */
    fsubs(ctx, 0, 0, 12);  /* F418 */
    stfs(ctx, 3, ctx->gpr[3] + MTX_R0C3);  /* F41C */
    stfs(ctx, 3, ctx->gpr[3] + MTX_R1C0);  /* F420 */
    stfs(ctx, 1, ctx->gpr[3] + MTX_R1C1);  /* F424 */
    stfs(ctx, 0, ctx->gpr[3] + MTX_R1C2);  /* F428 */
    stfs(ctx, 3, ctx->gpr[3] + MTX_R1C3);  /* F42C */
    stfs(ctx, 3, ctx->gpr[3] + MTX_R2C0);  /* F430 */
    stfs(ctx, 3, ctx->gpr[3] + MTX_R2C1);  /* F434 */
    lfs(ctx, 0, K_MINUS_ONE);  /* F438 */
    stfs(ctx, 0, ctx->gpr[3] + MTX_R2C2);  /* F43C */
    stfs(ctx, 3, ctx->gpr[3] + MTX_R2C3);  /* F440 */
    frame_close(ctx, &sp, 48);  /* F444 */
}

/** MTXLightPerspective - (m, fovY degrees, aspect, scaleS, scaleT, transS, transT): the texture projection of a spot light;
 * cot = 1 / tanf(fovY / 2 in radians); row 0: cot/aspect sS, 0, -tS, 0; row 1: 0, cot sT, -tT, 0; row 2: 0, 0, -1, 0.
 * Original 0x8031F44C. */
void port_MTXLightPerspective(CPUState* ctx)
{
    u32 sp = ctx->gpr[1]; (void)sp;
    ctx->gpr[0] = ctx->lr;  /* F44C */
    mem_write32(ctx, sp + 4, ctx->gpr[0]);  /* F450 */
    frame_open(ctx, &sp, 88);  /* F454 */
    stfd(ctx, 31, sp + 80);  /* F458 */
    stfd(ctx, 30, sp + 72);  /* F45C */
    stfd(ctx, 29, sp + 64);  /* F460 */
    stfd(ctx, 28, sp + 56);  /* F464 */
    stfd(ctx, 27, sp + 48);  /* F468 */
    mem_write32(ctx, sp + 44, ctx->gpr[31]);  /* F46C */
    fmr(ctx, 27, 2);  /* F470 */
    ctx->gpr[31] = ctx->gpr[3];  /* F474 */
    fmr(ctx, 28, 3);  /* F478 */
    fmr(ctx, 29, 4);  /* F47C */
    fmr(ctx, 30, 5);  /* F480 */
    fmr(ctx, 31, 6);  /* F484 */
    lfs(ctx, 2, K_HALF);  /* F488 */
    lfs(ctx, 0, K_DEG_TO_RAD);  /* F48C */
    fmuls(ctx, 1, 2, 1);  /* F490 */
    fmuls(ctx, 1, 0, 1);  /* F494 */
    /* f1 = tanf(fovY / 2 in radians); f31 / f30 / f29 / f28 / f27 hold the scales and the aspect */
    call(ctx, FN_TANF, 0x8031F49Cu);  /* F498 */
    lfs(ctx, 3, K_ONE);  /* F49C */
    fneg(ctx, 2, 30);  /* F4A0 */
    fneg(ctx, 0, 31);  /* F4A4 */
    fdivs(ctx, 4, 3, 1);  /* F4A8 */
    fdivs(ctx, 1, 4, 27);  /* F4AC */
    fmuls(ctx, 3, 28, 1);  /* F4B0 */
    fmuls(ctx, 1, 4, 29);  /* F4B4 */
    stfs(ctx, 3, ctx->gpr[31]);  /* F4B8 */
    lfs(ctx, 3, K_ZERO);  /* F4BC */
    stfs(ctx, 3, ctx->gpr[31] + MTX_R0C1);  /* F4C0 */
    stfs(ctx, 2, ctx->gpr[31] + MTX_R0C2);  /* F4C4 */
    stfs(ctx, 3, ctx->gpr[31] + MTX_R0C3);  /* F4C8 */
    stfs(ctx, 3, ctx->gpr[31] + MTX_R1C0);  /* F4CC */
    stfs(ctx, 1, ctx->gpr[31] + MTX_R1C1);  /* F4D0 */
    stfs(ctx, 0, ctx->gpr[31] + MTX_R1C2);  /* F4D4 */
    stfs(ctx, 3, ctx->gpr[31] + MTX_R1C3);  /* F4D8 */
    stfs(ctx, 3, ctx->gpr[31] + MTX_R2C0);  /* F4DC */
    stfs(ctx, 3, ctx->gpr[31] + MTX_R2C1);  /* F4E0 */
    lfs(ctx, 0, K_MINUS_ONE);  /* F4E4 */
    stfs(ctx, 0, ctx->gpr[31] + MTX_R2C2);  /* F4E8 */
    stfs(ctx, 3, ctx->gpr[31] + MTX_R2C3);  /* F4EC */
    ctx->gpr[0] = mem_read32(ctx, sp + 92);  /* F4F0 */
    lfd(ctx, 31, sp + 80);  /* F4F4 */
    lfd(ctx, 30, sp + 72);  /* F4F8 */
    lfd(ctx, 29, sp + 64);  /* F4FC */
    lfd(ctx, 28, sp + 56);  /* F500 */
    lfd(ctx, 27, sp + 48);  /* F504 */
    ctx->gpr[31] = mem_read32(ctx, sp + 44);  /* F508 */
    frame_close(ctx, &sp, 88);  /* F50C */
    ctx->lr = ctx->gpr[0];  /* F510 */
}

/** MTXMultVec - (m, src, dst): dst = m x (src, 1) (each row: (m0 x + m1 y) + (m2 z + m3)).
 * Original 0x8031F518. */
void port_MTXMultVec(CPUState* ctx)
{
    if (!gqr0_ok(ctx, SDK_MTXMultVec)) return;
    u32 sp = ctx->gpr[1]; (void)sp;
    psq_l(ctx, 0, ctx->gpr[4], 0);  /* F518 */
    psq_l(ctx, 2, ctx->gpr[3], 0);  /* F51C */
    psq_l(ctx, 1, ctx->gpr[4] + 8, 1);  /* F520 */
    ps_mul(ctx, 4, 2, 0);  /* F524 */
    psq_l(ctx, 3, ctx->gpr[3] + 8, 0);  /* F528 */
    ps_madd(ctx, 5, 3, 1, 4);  /* F52C */
    psq_l(ctx, 8, ctx->gpr[3] + 16, 0);  /* F530 */
    ps_sum0(ctx, 6, 5, 6, 5);  /* F534 */
    psq_l(ctx, 9, ctx->gpr[3] + 24, 0);  /* F538 */
    ps_mul(ctx, 10, 8, 0);  /* F53C */
    psq_st(ctx, 6, ctx->gpr[5], 1);  /* F540 */
    ps_madd(ctx, 11, 9, 1, 10);  /* F544 */
    psq_l(ctx, 2, ctx->gpr[3] + 32, 0);  /* F548 */
    ps_sum0(ctx, 12, 11, 12, 11);  /* F54C */
    psq_l(ctx, 3, ctx->gpr[3] + 40, 0);  /* F550 */
    ps_mul(ctx, 4, 2, 0);  /* F554 */
    psq_st(ctx, 12, ctx->gpr[5] + 4, 1);  /* F558 */
    ps_madd(ctx, 5, 3, 1, 4);  /* F55C */
    ps_sum0(ctx, 6, 5, 6, 5);  /* F560 */
    psq_st(ctx, 6, ctx->gpr[5] + 8, 1);  /* F564 */
}

/** MTXMultVecArray - (m, src array, dst array, count): dst[i] = m x (src[i], 1) for count >= 1 vectors (software-pipelined:
 * the first load runs ahead, the last store after the loop). Leaves r4 / r5 at the last vector, ctr 0.
 * Original 0x8031F56C. */
void port_MTXMultVecArray(CPUState* ctx)
{
    if (!gqr0_ok(ctx, SDK_MTXMultVecArray)) return;
    u32 sp = ctx->gpr[1]; (void)sp;
    psq_l(ctx, 13, ctx->gpr[3], 0);  /* F56C */
    psq_l(ctx, 12, ctx->gpr[3] + 16, 0);  /* F570 */
    ctx->gpr[6] = ctx->gpr[6] + (u32)(s32)(-1);  /* F574 */
    psq_l(ctx, 11, ctx->gpr[3] + 8, 0);  /* F578 */
    ps_merge00(ctx, 0, 13, 12);  /* F57C */
    ctx->gpr[5] = ctx->gpr[5] + (u32)(s32)(-4);  /* F580 */
    psq_l(ctx, 10, ctx->gpr[3] + 24, 0);  /* F584 */
    ps_merge11(ctx, 1, 13, 12);  /* F588 */
    ctx->ctr = ctx->gpr[6];  /* F58C */
    psq_l(ctx, 4, ctx->gpr[3] + 32, 0);  /* F590 */
    ps_merge00(ctx, 2, 11, 10);  /* F594 */
    psq_l(ctx, 5, ctx->gpr[3] + 40, 0);  /* F598 */
    ps_merge11(ctx, 3, 11, 10);  /* F59C */
    psq_l(ctx, 6, ctx->gpr[4], 0);  /* F5A0 */
    ctx->gpr[4] += 8; psq_l(ctx, 7, ctx->gpr[4], 1);  /* F5A4 */
    ps_madds0(ctx, 8, 0, 6, 3);  /* F5A8 */
    ps_mul(ctx, 9, 4, 6);  /* F5AC */
    ps_madds1(ctx, 8, 1, 6, 8);  /* F5B0 */
    ps_madd(ctx, 10, 5, 7, 9);  /* F5B4 */
    do {
    /* software-pipelined loop: transform one vector per pass, advancing r4 / r5 by the pairs as they load / store */
    ctx->gpr[4] += 4; psq_l(ctx, 6, ctx->gpr[4], 0);  /* F5B8 */
    ps_madds0(ctx, 12, 2, 7, 8);  /* F5BC */
    ctx->gpr[4] += 8; psq_l(ctx, 7, ctx->gpr[4], 1);  /* F5C0 */
    ps_sum0(ctx, 13, 10, 9, 10);  /* F5C4 */
    ps_madds0(ctx, 8, 0, 6, 3);  /* F5C8 */
    ps_mul(ctx, 9, 4, 6);  /* F5CC */
    ctx->gpr[5] += 4; psq_st(ctx, 12, ctx->gpr[5], 0);  /* F5D0 */
    ps_madds1(ctx, 8, 1, 6, 8);  /* F5D4 */
    ctx->gpr[5] += 8; psq_st(ctx, 13, ctx->gpr[5], 1);  /* F5D8 */
    ps_madd(ctx, 10, 5, 7, 9);  /* F5DC */
    } while (--ctx->ctr != 0);   /* bdnz  F5E0 */
    ps_madds0(ctx, 12, 2, 7, 8);  /* F5E4 */
    ps_sum0(ctx, 13, 10, 9, 10);  /* F5E8 */
    ctx->gpr[5] += 4; psq_st(ctx, 12, ctx->gpr[5], 0);  /* F5EC */
    ctx->gpr[5] += 8; psq_st(ctx, 13, ctx->gpr[5], 1);  /* F5F0 */
}

/** MTXMultVecSR - (m, src, dst): dst = the 3x3 part of m x src (no translation).
 * Original 0x8031F5F8. */
void port_MTXMultVecSR(CPUState* ctx)
{
    if (!gqr0_ok(ctx, SDK_MTXMultVecSR)) return;
    u32 sp = ctx->gpr[1]; (void)sp;
    psq_l(ctx, 0, ctx->gpr[3], 0);  /* F5F8 */
    psq_l(ctx, 6, ctx->gpr[4], 0);  /* F5FC */
    psq_l(ctx, 2, ctx->gpr[3] + 16, 0);  /* F600 */
    ps_mul(ctx, 8, 0, 6);  /* F604 */
    psq_l(ctx, 4, ctx->gpr[3] + 32, 0);  /* F608 */
    ps_mul(ctx, 10, 2, 6);  /* F60C */
    psq_l(ctx, 7, ctx->gpr[4] + 8, 1);  /* F610 */
    ps_mul(ctx, 12, 4, 6);  /* F614 */
    psq_l(ctx, 3, ctx->gpr[3] + 24, 0);  /* F618 */
    ps_sum0(ctx, 8, 8, 8, 8);  /* F61C */
    psq_l(ctx, 5, ctx->gpr[3] + 40, 0);  /* F620 */
    ps_sum0(ctx, 10, 10, 10, 10);  /* F624 */
    psq_l(ctx, 1, ctx->gpr[3] + 8, 0);  /* F628 */
    ps_sum0(ctx, 12, 12, 12, 12);  /* F62C */
    ps_madd(ctx, 9, 1, 7, 8);  /* F630 */
    psq_st(ctx, 9, ctx->gpr[5], 1);  /* F634 */
    ps_madd(ctx, 11, 3, 7, 10);  /* F638 */
    psq_st(ctx, 11, ctx->gpr[5] + 4, 1);  /* F63C */
    ps_madd(ctx, 13, 5, 7, 12);  /* F640 */
    psq_st(ctx, 13, ctx->gpr[5] + 8, 1);  /* F644 */
}

/** MTXMultVecArraySR - (m, src array, dst array, count): MTXMultVecSR over count >= 1 vectors.
 * Original 0x8031F64C. */
void port_MTXMultVecArraySR(CPUState* ctx)
{
    if (!gqr0_ok(ctx, SDK_MTXMultVecArraySR)) return;
    u32 sp = ctx->gpr[1]; (void)sp;
    psq_l(ctx, 13, ctx->gpr[3], 0);  /* F64C */
    psq_l(ctx, 12, ctx->gpr[3] + 16, 0);  /* F650 */
    ctx->gpr[6] = ctx->gpr[6] + (u32)(s32)(-1);  /* F654 */
    psq_l(ctx, 11, ctx->gpr[3] + 8, 1);  /* F658 */
    ps_merge00(ctx, 0, 13, 12);  /* F65C */
    ctx->gpr[5] = ctx->gpr[5] + (u32)(s32)(-4);  /* F660 */
    psq_l(ctx, 10, ctx->gpr[3] + 24, 1);  /* F664 */
    ps_merge11(ctx, 1, 13, 12);  /* F668 */
    ctx->ctr = ctx->gpr[6];  /* F66C */
    psq_l(ctx, 3, ctx->gpr[3] + 32, 0);  /* F670 */
    ps_merge00(ctx, 2, 11, 10);  /* F674 */
    psq_l(ctx, 4, ctx->gpr[3] + 40, 1);  /* F678 */
    psq_l(ctx, 6, ctx->gpr[4], 0);  /* F67C */
    ctx->gpr[4] += 8; psq_l(ctx, 7, ctx->gpr[4], 1);  /* F680 */
    ps_muls0(ctx, 8, 0, 6);  /* F684 */
    ps_mul(ctx, 9, 3, 6);  /* F688 */
    ps_madds1(ctx, 8, 1, 6, 8);  /* F68C */
    ps_madd(ctx, 10, 4, 7, 9);  /* F690 */
    do {
    ctx->gpr[4] += 4; psq_l(ctx, 6, ctx->gpr[4], 0);  /* F694 */
    ps_madds0(ctx, 12, 2, 7, 8);  /* F698 */
    ctx->gpr[4] += 8; psq_l(ctx, 7, ctx->gpr[4], 1);  /* F69C */
    ps_sum0(ctx, 13, 10, 9, 9);  /* F6A0 */
    ps_muls0(ctx, 8, 0, 6);  /* F6A4 */
    ps_mul(ctx, 9, 3, 6);  /* F6A8 */
    ctx->gpr[5] += 4; psq_st(ctx, 12, ctx->gpr[5], 0);  /* F6AC */
    ps_madds1(ctx, 8, 1, 6, 8);  /* F6B0 */
    ctx->gpr[5] += 8; psq_st(ctx, 13, ctx->gpr[5], 1);  /* F6B4 */
    ps_madd(ctx, 10, 4, 7, 9);  /* F6B8 */
    } while (--ctx->ctr != 0);   /* bdnz  F6BC */
    ps_madds0(ctx, 12, 2, 7, 8);  /* F6C0 */
    ps_sum0(ctx, 13, 10, 9, 9);  /* F6C4 */
    ctx->gpr[5] += 4; psq_st(ctx, 12, ctx->gpr[5], 0);  /* F6C8 */
    ctx->gpr[5] += 8; psq_st(ctx, 13, ctx->gpr[5], 1);  /* F6CC */
}

/** MTXFrustum - (m44, t, b, l, r, n, f): the 4x4 perspective projection of a frustum: row 0: 2n/(r-l), 0, (r+l)/(r-l), 0;
 * row 1: 0, 2n/(t-b), (t+b)/(t-b), 0; row 2: 0, 0, -n/(f-n), -fn/(f-n); row 3: 0, 0, -1, 0.
 * Original 0x8031F6D4. */
void port_MTXFrustum(CPUState* ctx)
{
    u32 sp = ctx->gpr[1]; (void)sp;
    fsubs(ctx, 9, 4, 3);  /* F6D4 */
    lfs(ctx, 10, K_ONE_B);  /* F6D8 */
    fsubs(ctx, 0, 1, 2);  /* F6DC */
    lfs(ctx, 8, K_TWO_B);  /* F6E0 */
    fsubs(ctx, 7, 6, 5);  /* F6E4 */
    fdivs(ctx, 11, 10, 9);  /* F6E8 */
    fmuls(ctx, 8, 8, 5);  /* F6EC */
    fdivs(ctx, 9, 10, 0);  /* F6F0 */
    fmuls(ctx, 0, 8, 11);  /* F6F4 */
    fadds(ctx, 3, 4, 3);  /* F6F8 */
    fadds(ctx, 2, 1, 2);  /* F6FC */
    stfs(ctx, 0, ctx->gpr[3]);  /* F700 */
    fmuls(ctx, 0, 6, 5);  /* F704 */
    fdivs(ctx, 6, 10, 7);  /* F708 */
    lfs(ctx, 4, K_ZERO_B);  /* F70C */
    stfs(ctx, 4, ctx->gpr[3] + MTX_R0C1);  /* F710 */
    fmuls(ctx, 3, 11, 3);  /* F714 */
    fneg(ctx, 1, 5);  /* F718 */
    fneg(ctx, 0, 0);  /* F71C */
    stfs(ctx, 3, ctx->gpr[3] + MTX_R0C2);  /* F720 */
    fmuls(ctx, 3, 8, 9);  /* F724 */
    fmuls(ctx, 2, 9, 2);  /* F728 */
    stfs(ctx, 4, ctx->gpr[3] + MTX_R0C3);  /* F72C */
    fmuls(ctx, 1, 1, 6);  /* F730 */
    stfs(ctx, 4, ctx->gpr[3] + MTX_R1C0);  /* F734 */
    fmuls(ctx, 0, 6, 0);  /* F738 */
    stfs(ctx, 3, ctx->gpr[3] + MTX_R1C1);  /* F73C */
    stfs(ctx, 2, ctx->gpr[3] + MTX_R1C2);  /* F740 */
    stfs(ctx, 4, ctx->gpr[3] + MTX_R1C3);  /* F744 */
    stfs(ctx, 4, ctx->gpr[3] + MTX_R2C0);  /* F748 */
    stfs(ctx, 4, ctx->gpr[3] + MTX_R2C1);  /* F74C */
    stfs(ctx, 1, ctx->gpr[3] + MTX_R2C2);  /* F750 */
    stfs(ctx, 0, ctx->gpr[3] + MTX_R2C3);  /* F754 */
    stfs(ctx, 4, ctx->gpr[3] + MTX_R3C0);  /* F758 */
    stfs(ctx, 4, ctx->gpr[3] + MTX_R3C1);  /* F75C */
    lfs(ctx, 0, K_MINUS_ONE_B);  /* F760 */
    stfs(ctx, 0, ctx->gpr[3] + MTX_R3C2);  /* F764 */
    stfs(ctx, 4, ctx->gpr[3] + MTX_R3C3);  /* F768 */
}

/** MTXPerspective - (m44, fovY degrees, aspect, n, f): cot = 1 / tanf(fovY / 2 in radians); row 0: cot/aspect, 0, 0, 0;
 * row 1: 0, cot, 0, 0; row 2: 0, 0, -n/(f-n), -fn/(f-n); row 3: 0, 0, -1, 0.
 * Original 0x8031F770. */
void port_MTXPerspective(CPUState* ctx)
{
    u32 sp = ctx->gpr[1]; (void)sp;
    ctx->gpr[0] = ctx->lr;  /* F770 */
    mem_write32(ctx, sp + 4, ctx->gpr[0]);  /* F774 */
    frame_open(ctx, &sp, 64);  /* F778 */
    stfd(ctx, 31, sp + 56);  /* F77C */
    fmr(ctx, 31, 4);  /* F780 */
    stfd(ctx, 30, sp + 48);  /* F784 */
    fmr(ctx, 30, 3);  /* F788 */
    stfd(ctx, 29, sp + 40);  /* F78C */
    fmr(ctx, 29, 2);  /* F790 */
    mem_write32(ctx, sp + 36, ctx->gpr[31]);  /* F794 */
    ctx->gpr[31] = ctx->gpr[3];  /* F798 */
    lfs(ctx, 5, K_HALF_B);  /* F79C */
    lfs(ctx, 0, K_DEG_TO_RAD_B);  /* F7A0 */
    fmuls(ctx, 1, 5, 1);  /* F7A4 */
    fmuls(ctx, 1, 0, 1);  /* F7A8 */
    /* f1 = tanf(fovY / 2 in radians) */
    call(ctx, FN_TANF, 0x8031F7B0u);  /* F7AC */
    lfs(ctx, 3, K_ONE_B);  /* F7B0 */
    fsubs(ctx, 2, 31, 30);  /* F7B4 */
    fmuls(ctx, 0, 31, 30);  /* F7B8 */
    fdivs(ctx, 4, 3, 1);  /* F7BC */
    fdivs(ctx, 1, 4, 29);  /* F7C0 */
    stfs(ctx, 1, ctx->gpr[31]);  /* F7C4 */
    fdivs(ctx, 3, 3, 2);  /* F7C8 */
    lfs(ctx, 2, K_ZERO_B);  /* F7CC */
    stfs(ctx, 2, ctx->gpr[31] + MTX_R0C1);  /* F7D0 */
    stfs(ctx, 2, ctx->gpr[31] + MTX_R0C2);  /* F7D4 */
    stfs(ctx, 2, ctx->gpr[31] + MTX_R0C3);  /* F7D8 */
    stfs(ctx, 2, ctx->gpr[31] + MTX_R1C0);  /* F7DC */
    fneg(ctx, 1, 30);  /* F7E0 */
    fneg(ctx, 0, 0);  /* F7E4 */
    stfs(ctx, 4, ctx->gpr[31] + MTX_R1C1);  /* F7E8 */
    fmuls(ctx, 1, 1, 3);  /* F7EC */
    stfs(ctx, 2, ctx->gpr[31] + MTX_R1C2);  /* F7F0 */
    fmuls(ctx, 0, 3, 0);  /* F7F4 */
    stfs(ctx, 2, ctx->gpr[31] + MTX_R1C3);  /* F7F8 */
    stfs(ctx, 2, ctx->gpr[31] + MTX_R2C0);  /* F7FC */
    stfs(ctx, 2, ctx->gpr[31] + MTX_R2C1);  /* F800 */
    stfs(ctx, 1, ctx->gpr[31] + MTX_R2C2);  /* F804 */
    stfs(ctx, 0, ctx->gpr[31] + MTX_R2C3);  /* F808 */
    stfs(ctx, 2, ctx->gpr[31] + MTX_R3C0);  /* F80C */
    stfs(ctx, 2, ctx->gpr[31] + MTX_R3C1);  /* F810 */
    lfs(ctx, 0, K_MINUS_ONE_B);  /* F814 */
    stfs(ctx, 0, ctx->gpr[31] + MTX_R3C2);  /* F818 */
    stfs(ctx, 2, ctx->gpr[31] + MTX_R3C3);  /* F81C */
    ctx->gpr[0] = mem_read32(ctx, sp + 68);  /* F820 */
    lfd(ctx, 31, sp + 56);  /* F824 */
    lfd(ctx, 30, sp + 48);  /* F828 */
    lfd(ctx, 29, sp + 40);  /* F82C */
    ctx->gpr[31] = mem_read32(ctx, sp + 36);  /* F830 */
    frame_close(ctx, &sp, 64);  /* F834 */
    ctx->lr = ctx->gpr[0];  /* F838 */
}

/** MTXOrtho - (m44, t, b, l, r, n, f): the 4x4 orthographic projection: row 0: 2/(r-l), 0, 0, -(r+l)/(r-l);
 * row 1: 0, 2/(t-b), 0, -(t+b)/(t-b); row 2: 0, 0, -1/(f-n), -f/(f-n); row 3: 0, 0, 0, 1.
 * Original 0x8031F840. */
void port_MTXOrtho(CPUState* ctx)
{
    u32 sp = ctx->gpr[1]; (void)sp;
    fsubs(ctx, 8, 4, 3);  /* F840 */
    lfs(ctx, 9, K_ONE_B);  /* F844 */
    fsubs(ctx, 0, 1, 2);  /* F848 */
    lfs(ctx, 7, K_TWO_B);  /* F84C */
    fadds(ctx, 3, 4, 3);  /* F850 */
    fdivs(ctx, 10, 9, 8);  /* F854 */
    fdivs(ctx, 8, 9, 0);  /* F858 */
    fmuls(ctx, 4, 7, 10);  /* F85C */
    fneg(ctx, 3, 3);  /* F860 */
    fsubs(ctx, 0, 6, 5);  /* F864 */
    stfs(ctx, 4, ctx->gpr[3]);  /* F868 */
    fadds(ctx, 1, 1, 2);  /* F86C */
    fmuls(ctx, 2, 10, 3);  /* F870 */
    lfs(ctx, 3, K_ZERO_B);  /* F874 */
    fneg(ctx, 1, 1);  /* F878 */
    stfs(ctx, 3, ctx->gpr[3] + MTX_R0C1);  /* F87C */
    fdivs(ctx, 4, 9, 0);  /* F880 */
    stfs(ctx, 3, ctx->gpr[3] + MTX_R0C2);  /* F884 */
    stfs(ctx, 2, ctx->gpr[3] + MTX_R0C3);  /* F888 */
    stfs(ctx, 3, ctx->gpr[3] + MTX_R1C0);  /* F88C */
    fmuls(ctx, 2, 7, 8);  /* F890 */
    fneg(ctx, 0, 6);  /* F894 */
    fmuls(ctx, 1, 8, 1);  /* F898 */
    stfs(ctx, 2, ctx->gpr[3] + MTX_R1C1);  /* F89C */
    fmuls(ctx, 0, 0, 4);  /* F8A0 */
    stfs(ctx, 3, ctx->gpr[3] + MTX_R1C2);  /* F8A4 */
    stfs(ctx, 1, ctx->gpr[3] + MTX_R1C3);  /* F8A8 */
    stfs(ctx, 3, ctx->gpr[3] + MTX_R2C0);  /* F8AC */
    stfs(ctx, 3, ctx->gpr[3] + MTX_R2C1);  /* F8B0 */
    lfs(ctx, 1, K_MINUS_ONE_B);  /* F8B4 */
    fmuls(ctx, 1, 1, 4);  /* F8B8 */
    stfs(ctx, 1, ctx->gpr[3] + MTX_R2C2);  /* F8BC */
    stfs(ctx, 0, ctx->gpr[3] + MTX_R2C3);  /* F8C0 */
    stfs(ctx, 3, ctx->gpr[3] + MTX_R3C0);  /* F8C4 */
    stfs(ctx, 3, ctx->gpr[3] + MTX_R3C1);  /* F8C8 */
    stfs(ctx, 3, ctx->gpr[3] + MTX_R3C2);  /* F8CC */
    stfs(ctx, 9, ctx->gpr[3] + MTX_R3C3);  /* F8D0 */
}

/** VECNormalize - (src, unit): unit = src / |src| (1/|src| = frsqrte + one Newton step:
 * r = 0.5 r (3 - x r^2)).
 * Original 0x8031F8D8. */
void port_VECNormalize(CPUState* ctx)
{
    if (!gqr0_ok(ctx, FN_VECNORMALIZE)) return;
    u32 sp = ctx->gpr[1]; (void)sp;
    lfs(ctx, 0, K_HALF_C);  /* F8D8 */
    lfs(ctx, 1, K_THREE_C);  /* F8DC */
    psq_l(ctx, 2, ctx->gpr[3], 0);  /* F8E0 */
    ps_mul(ctx, 5, 2, 2);  /* F8E4 */
    psq_l(ctx, 3, ctx->gpr[3] + 8, 1);  /* F8E8 */
    ps_madd(ctx, 4, 3, 3, 5);  /* F8EC */
    ps_sum0(ctx, 4, 4, 3, 5);  /* F8F0 */
    frsqrte(ctx, 5, 4);  /* F8F4 */
    fmuls(ctx, 6, 5, 5);  /* F8F8 */
    fmuls(ctx, 0, 5, 0);  /* F8FC */
    fnmsubs(ctx, 6, 6, 4, 1);  /* F900 */
    fmuls(ctx, 5, 6, 0);  /* F904 */
    ps_muls0(ctx, 2, 2, 5);  /* F908 */
    psq_st(ctx, 2, ctx->gpr[4], 0);  /* F90C */
    ps_muls0(ctx, 3, 3, 5);  /* F910 */
    psq_st(ctx, 3, ctx->gpr[4] + 8, 1);  /* F914 */
}

/** VECCrossProduct - (a, b, axb): axb = a x b.
 * Original 0x8031F91C. */
void port_VECCrossProduct(CPUState* ctx)
{
    if (!gqr0_ok(ctx, FN_VECCROSSPRODUCT)) return;
    u32 sp = ctx->gpr[1]; (void)sp;
    psq_l(ctx, 1, ctx->gpr[4], 0);  /* F91C */
    lfs(ctx, 2, ctx->gpr[3] + VEC_Z);  /* F920 */
    psq_l(ctx, 0, ctx->gpr[3], 0);  /* F924 */
    ps_merge10(ctx, 6, 1, 1);  /* F928 */
    lfs(ctx, 3, ctx->gpr[4] + VEC_Z);  /* F92C */
    ps_mul(ctx, 4, 1, 2);  /* F930 */
    ps_muls0(ctx, 7, 1, 0);  /* F934 */
    ps_msub(ctx, 5, 0, 3, 4);  /* F938 */
    ps_msub(ctx, 8, 0, 6, 7);  /* F93C */
    ps_merge11(ctx, 9, 5, 5);  /* F940 */
    ps_merge01(ctx, 10, 5, 8);  /* F944 */
    psq_st(ctx, 9, ctx->gpr[5], 1);  /* F948 */
    ps_neg(ctx, 10, 10);  /* F94C */
    psq_st(ctx, 10, ctx->gpr[5] + 4, 0);  /* F950 */
}

/** VECDistance - (a, b) -> f1 = |a - b| (d^2 times frsqrte + one Newton step; 0 when d^2 is 0).
 * Original 0x8031F958. */
void port_VECDistance(CPUState* ctx)
{
    if (!gqr0_ok(ctx, FN_VECDISTANCE)) return;
    u32 sp = ctx->gpr[1]; (void)sp;
    psq_l(ctx, 0, ctx->gpr[3] + 4, 0);  /* F958 */
    psq_l(ctx, 1, ctx->gpr[4] + 4, 0);  /* F95C */
    ps_sub(ctx, 2, 0, 1);  /* F960 */
    psq_l(ctx, 0, ctx->gpr[3], 0);  /* F964 */
    psq_l(ctx, 1, ctx->gpr[4], 0);  /* F968 */
    ps_mul(ctx, 2, 2, 2);  /* F96C */
    ps_sub(ctx, 0, 0, 1);  /* F970 */
    lfs(ctx, 3, K_HALF_C);  /* F974 */
    ps_madd(ctx, 1, 0, 0, 2);  /* F978 */
    fsubs(ctx, 0, 3, 3);  /* F97C */
    ps_sum0(ctx, 1, 1, 2, 2);  /* F980 */
    fcmpu(ctx, 0, 0, 1);  /* F984 */
    if (ctx->cr >> 28 & 2u) return;   /* bc 12,2: distance^2 is 0 - f1 = 0 as it is */  /* F988 */
    lfs(ctx, 4, K_THREE_C);  /* F98C */
    frsqrte(ctx, 0, 1);  /* F990 */
    fmuls(ctx, 2, 0, 0);  /* F994 */
    fmuls(ctx, 0, 0, 3);  /* F998 */
    fnmsubs(ctx, 2, 2, 1, 4);  /* F99C */
    fmuls(ctx, 0, 2, 0);  /* F9A0 */
    fmuls(ctx, 1, 1, 0);  /* F9A4 */
}
