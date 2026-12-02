/* l8a - logic batch 8 (SDK / runtime functions, 2026-11-23): processor special-register helpers, the locked-cache
 * enable, the Metrowerks runtime's 64-bit unsigned divide and double -> 64-bit conversion, the C++ exception-table
 * registration and the Ninja peripheral init.
 *
 *   0x803172EC PSO3_PPC_EnableHid0Bit200   0x80317314 PSO3_Fpu_SetExceptionBit   0x8031731C PSO3_PPC_InitSpecialRegs
 *   0x80319160 LCEnable                    0x80340864 __div2u                    0x80340D98 __cvt_dbl_usll
 *   0x80340E64 __get_rtoc                  0x80340EA0 __init_cpp_exceptions      0x80340F14 __register_fragment
 *   0x8038D168 PSO3_Nj_InitPeripherals
 */
#include "port.h"

static const u32 G_GLOBAL_BITS_PTR = SMALL_DATA_BELOW(0x3968);   /* pointer to the OS global-bits block (set to 0x80000040) */
static const u32 G_SPECIAL_INIT = SMALL_DATA_BELOW(0x3964);      /* flag: the special registers / low-memory vector were set up */
static const u32 G_EH_FRAGMENT_ID = SMALL_DATA_BELOW(0x6320);    /* fragment id of the game's exception tables (-2 = none yet) */
static const u32 LOWMEM_GLOBAL_BITS = 0x80000040u;  /* low-memory block the global-bits pointer points to */
static const u32 LOWMEM_VECTOR_48 = 0x80000048u;    /* low-memory word: physical address of a handler routine */
static const u32 HANDLER_8031738C = PSO3_Msr_EnableAndDbException;    /* the routine stored there (as a physical address) */
static const u32 EH_FRAGMENT_TABLE = G_EH_FRAGMENT_TABLE;   /* the runtime's single fragment slot { info, toc, active } */
static const u32 EH_ETI_INIT_INFO = 0x8000E65Cu;    /* the game's _eti_init_info (exception table index) */
static const u32 PAD_NOW = G_PAD_NOW;             /* PADStatus[4] read this frame */
static const u32 NJ_PERI = G_NJ_PERI;             /* NJS_PERIPHERAL[4], 52 bytes each */
static const u32 NJ_PERI_INFO = G_NJ_PERI_INFO;        /* the four peripheral info blocks, 0x78 bytes each */
enum { FN_PPC_MFHID0 = SDK_PPCMfhid0, FN_PPC_MTHID0 = SDK_PPCMthid0, FN_LC_ENABLE_CORE = 0x80319094u,
       FN_GET_RTOC = 0x80340E64u, FN_REGISTER_FRAGMENT = 0x80340F14u, FN_PADREAD = SDK_PADRead };
enum { HID0_BIT_200 = 0x200, FPSCR_BIT29 = 0x80000000u >> 29, EH_NO_FRAGMENT = -2 };
/* MSR bit 0x8000 = EE (external interrupt enable); the 0xC slot of LCEnable's frame holds the caller's r31 */
#define MSR_EE 0x8000u
enum { STK_SAVED_R31 = 0xC, STK_F1_HI = 8, STK_F1_LO = 0xC };
enum { FRAG_INFO = 0, FRAG_TOC = 4, FRAG_ACTIVE = 8 };
enum { PERI_INFO = 0x30, PERI_BYTES = 0x34, PERI_INFO_BYTES = 0x78 };

static inline u32 rd(CPUState* ctx, u32 a) { return mem_read32(ctx, a); }
static inline void wr(CPUState* ctx, u32 a, u32 v) { mem_write32(ctx, a, v); }

/* OSDisableInterrupts / OSRestoreInterrupts inline, leaving r3/r4/r5 as the originals do */
static u32 int_disable(CPUState* ctx) {
    const u32 msr = ctx->msr;
    ctx->gpr[4] = msr & ~MSR_EE;
    ctx->msr = ctx->gpr[4];
    return ctx->gpr[3] = (msr >> 15) & 1u;
}
static void int_restore(CPUState* ctx, u32 level) {
    const u32 msr = ctx->msr;
    ctx->gpr[4] = msr;
    ctx->gpr[5] = level ? (msr | MSR_EE) : (msr & ~MSR_EE);
    ctx->msr = ctx->gpr[5];
    ctx->gpr[3] = (msr >> 15) & 1u;
}

/* PowerPC shifts: only the low 6 bits of the count, 32..63 give 0 */
static inline u32 ppc_slw(u32 x, u32 n) { return (n & 0x20) ? 0 : x << (n & 31); }
static inline u32 ppc_srw(u32 x, u32 n) { return (n & 0x20) ? 0 : x >> (n & 31); }
/* cntlzw (32 for 0) */
static inline u32 cntlzw(u32 x) { return x ? (u32)__builtin_clz(x) : 32u; }
/* leading zeros of the 64-bit value hi:lo as the runtime counts them (cntlzw(hi), or 32 + cntlzw(lo) when hi == 0) */
static inline s32 clz64(u32 hi, u32 lo) { return hi ? (s32)cntlzw(hi) : 32 + (s32)cntlzw(lo); }
/* adde x, x, x: x = 2x + carry, returns the carry out (the old top bit) */
static inline u32 adde_double(u32* x, u32 carry) { const u32 out = *x >> 31; *x = (*x << 1) + carry; return out; }

/* ----------------------------------------------------------------------------------------------------------------- */

/** EnableHid0Bit200() - set bit 0x200 of HID0 (read it with PPCMfhid0, write it back with PPCMthid0). r3 = the value
 * written (PPCMthid0 leaves it). Original 0x803172EC PSO3_PPC_EnableHid0Bit200 (8-byte frame), 10 instr. */
void port_PPC_EnableHid0Bit200(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    port_frame_enter(ctx, 8);
    const u32 hid0 = guest_call(ctx, FN_PPC_MFHID0);
    ctx->lr = PSO3_PPC_EnableHid0Bit200 + 0x10;
    guest_call(ctx, FN_PPC_MTHID0, hid0 | HID0_BIT_200);
    ctx->lr = PSO3_PPC_EnableHid0Bit200 + 0x18;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 8);
}

/** SetExceptionBit() - mtfsb1 29: set FPSCR bit 29 (mask 4, the non-IEEE mode bit), exactly as the recompiler does
 * (no FPSCR refresh). r3 unchanged. Original 0x80317314 PSO3_Fpu_SetExceptionBit, 2 instr. */
void port_Fpu_SetExceptionBit(CPUState* ctx)
{
    ctx->fpscr |= FPSCR_BIT29;
}

/** InitSpecialRegs() - point the OS global-bits pointer at the low-memory block 0x80000040, store the physical
 * address of the routine at 0x8031738C in low-memory word 0x80000048, and mark this set-up done (flag = 1).
 * r3 = 0x8031738C, r4 = 0x80000000 (leftovers of the original). Original 0x8031731C PSO3_PPC_InitSpecialRegs,
 * 10 instr. */
void port_PPC_InitSpecialRegs(CPUState* ctx)
{
    wr(ctx, G_GLOBAL_BITS_PTR, LOWMEM_GLOBAL_BITS);
    wr(ctx, LOWMEM_VECTOR_48, HANDLER_8031738C + 0x80000000u);   /* cached -> physical address */
    ctx->gpr[0] = 1;
    wr(ctx, G_SPECIAL_INIT, 1);
    ctx->gpr[3] = HANDLER_8031738C;
    ctx->gpr[4] = 0x80000000u;
}

/** LCEnable() - enable the locked cache (the 16 KB scratchpad at 0xE0000000) with interrupts off: the core routine
 * 0x80319094 flushes the data cache, sets HID2 bits and zeroes the scratchpad lines. r3 = OSRestoreInterrupts' result
 * (the EE bit of the MSR before the restore). Original 0x80319160 (16-byte frame, r31 saved), 14 instr. */
void port_LCEnable(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    wr(ctx, sp + STK_SAVED_R31, s31);
    const u32 level = int_disable(ctx);
    ctx->gpr[31] = level;
    guest_call(ctx, FN_LC_ENABLE_CORE);
    ctx->lr = 0x8031917Cu;
    ctx->gpr[3] = level;
    int_restore(ctx, level);
    ctx->lr = 0x80319184u;
    ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x10);
}

/** __div2u(a, b) -> a / b, unsigned 64-bit divide of a = r3:r4 by b = r5:r6; the quotient comes back in r3:r4.
 * When a has more leading zeros than b (a shorter than b) the result is 0. Otherwise the top 1 + lz(b) - lz(a) bits of
 * a start in a remainder pair, the rest of a is shifted to the top of the quotient pair, and that many rounds shift
 * the 128-bit chain remainder:quotient left by one through the carry, subtracting b from the remainder whenever the
 * high word of the difference is not negative (a signed test, as the original) - the carry is then 1 = the next
 * quotient bit; when the subtract is not taken the carry stays the subtract's carry-out, exactly as the original.
 * A final shift brings in the last bit. ctr ends 0 after the loop (unchanged on the early exit).
 * Original 0x80340864 __div2u (leaf), 59 instr. */
void port_div2u(CPUState* ctx)
{
    const u32 ah = ctx->gpr[3], al = ctx->gpr[4], bh = ctx->gpr[5], bl = ctx->gpr[6];
    const s32 a_lz = clz64(ah, al), b_lz = clz64(bh, bl);
    if (a_lz > b_lz) {                                   /* dividend shorter than divisor */
        ctx->gpr[3] = 0; ctx->gpr[4] = 0;
        return;
    }
    const s32 t = 64 - (b_lz + 1);
    const s32 shl = a_lz + t;                            /* how far the dividend moves up in the quotient pair */
    const s32 rounds = (64 - a_lz) - t;                  /* 1 + b_lz - a_lz, at least 1 */
    u32 rh, rl;                                          /* remainder pair = a >> rounds */
    if (rounds >= 32) {
        rl = ppc_srw(ah, (u32)(rounds - 32));
        rh = 0;
    } else {
        rl = ppc_srw(al, (u32)rounds) | ppc_slw(ah, (u32)(32 - rounds));
        rh = ppc_srw(ah, (u32)rounds);
    }
    u32 qh, ql;                                          /* quotient pair = a << shl */
    if (shl >= 32) {
        qh = ppc_slw(al, (u32)(shl - 32));
        ql = 0;
    } else {
        qh = ppc_slw(ah, (u32)shl) | ppc_srw(al, (u32)(32 - shl));
        ql = ppc_slw(al, (u32)shl);
    }
    u32 carry = 0;                                       /* addic r7,r7,0 clears it */
    for (s32 i = 0; i < rounds; i++) {
        carry = adde_double(&ql, carry);
        carry = adde_double(&qh, carry);
        carry = adde_double(&rl, carry);
        carry = adde_double(&rh, carry);
        const u64 lo = (u64)rl + (u64)(u32)~bl + 1u;                 /* subfc: rl - bl */
        const u64 hi = (u64)rh + (u64)(u32)~bh + (lo >> 32);         /* subfe: rh - bh - borrow */
        carry = (u32)(hi >> 32) & 1u;
        if ((s32)(u32)hi >= 0) {                         /* subtract taken: keep the difference, quotient bit 1 */
            rl = (u32)lo;
            rh = (u32)hi;
            carry = 1;                                   /* addic r0,-1,1 */
        }
    }
    ctx->ctr = 0;
    carry = adde_double(&ql, carry);
    adde_double(&qh, carry);
    ctx->gpr[3] = qh; ctx->gpr[4] = ql;
}

/** __cvt_dbl_usll(f1) -> the double truncated to a 64-bit integer in r3:r4. |x| < 1 gives 0; an exponent past 2^63
 * (also infinities / NaNs) saturates to 0x8000000000000000 for a negative sign and 0x7FFFFFFFFFFFFFFF otherwise;
 * else the mantissa (with its hidden bit) is shifted into place and negated for a negative sign. The original spills
 * f1 into a 16-byte frame it never moves r1 for here (back chain at r1-0x10, f1 at r1-8). Original 0x80340D98
 * __cvt_dbl_usll (leaf), 51 instr. */
void port_cvt_dbl_usll(CPUState* ctx)
{
    union { f64 d; u64 u; } bits = { ctx->fpr[1] };
    const u32 sp = ctx->gpr[1] - 0x10;
    wr(ctx, sp, ctx->gpr[1]);                            /* stwu back chain */
    const u32 hi = (u32)(bits.u >> 32), lo = (u32)bits.u;
    wr(ctx, sp + STK_F1_HI, hi);                                 /* stfd f1, 8(r1) */
    wr(ctx, sp + STK_F1_LO, lo);
    const u32 exp = (hi >> 20) & 0x7FFu;
    if (exp < 0x3FFu) {                                  /* |x| < 1 */
        ctx->gpr[3] = 0; ctx->gpr[4] = 0;
        return;
    }
    const int negative = (hi & 0x80000000u) != 0;
    u32 mh = (hi & 0x000FFFFFu) | 0x00100000u, ml = lo;  /* mantissa with the hidden bit */
    const s32 shift = (s32)exp - 0x433;                  /* left shift that makes it the integer */
    if (shift < 0) {
        const u32 s = (u32)-shift;
        ml = ppc_srw(ml, s) | ppc_slw(mh, 32 - s) | ppc_srw(mh, s - 32);
        mh = ppc_srw(mh, s);
    } else if (shift > 10) {                             /* out of range: saturate, no negation */
        if (negative) { ctx->gpr[3] = 0x80000000u; ctx->gpr[4] = 0; }
        else          { ctx->gpr[3] = 0x7FFFFFFFu; ctx->gpr[4] = 0xFFFFFFFFu; }
        return;
    } else {
        const u32 s = (u32)shift;
        mh = ppc_slw(mh, s) | ppc_srw(ml, 32 - s) | ppc_slw(ml, s - 32);
        ml = ppc_slw(ml, s);
    }
    if (negative) {                                      /* subfic / subfze: 64-bit negate */
        const u32 borrow_free = (ml == 0);
        ml = 0u - ml;
        mh = ~mh + borrow_free;
    }
    ctx->gpr[3] = mh; ctx->gpr[4] = ml;
}

/** __get_rtoc() -> r2 (the small-data-2 base, 0x80587340). Original 0x80340E64, 2 instr. */
void port_get_rtoc(CPUState* ctx)
{
    ctx->gpr[3] = ctx->gpr[2];
}

/** __init_cpp_exceptions() - register the game's exception table index once: when the fragment id is still -2 it
 * becomes __register_fragment(_eti_init_info 0x8000E65C, __get_rtoc()). r3 = the new id, or unchanged (the caller's
 * r3) when already registered. Original 0x80340EA0 (16-byte frame), 16 instr. */
void port_init_cpp_exceptions(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    port_frame_enter(ctx, 0x10);
    if ((s32)rd(ctx, G_EH_FRAGMENT_ID) == EH_NO_FRAGMENT) {
        const u32 toc = guest_call(ctx, FN_GET_RTOC);
        ctx->lr = 0x80340EBCu;
        ctx->gpr[5] = 0x80010000u;
        const u32 id = guest_call(ctx, FN_REGISTER_FRAGMENT, EH_ETI_INIT_INFO, toc);
        ctx->lr = 0x80340ECCu;
        wr(ctx, G_EH_FRAGMENT_ID, id);
    }
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x10);
}

/** __register_fragment(info, toc) -> 0 and the single fragment slot filled { info, toc, active = 1 } when it is free,
 * else -1 (slot untouched). r5 = the slot address. Original 0x80340F14 (leaf), 13 instr. */
void port_register_fragment(CPUState* ctx)
{
    const u32 info = ctx->gpr[3], toc = ctx->gpr[4];
    ctx->gpr[5] = EH_FRAGMENT_TABLE;
    if (rd(ctx, EH_FRAGMENT_TABLE + FRAG_ACTIVE) != 0) {
        ctx->gpr[3] = (u32)-1;
        return;
    }
    wr(ctx, EH_FRAGMENT_TABLE + FRAG_INFO, info);
    ctx->gpr[0] = 1;
    ctx->gpr[3] = 0;
    wr(ctx, EH_FRAGMENT_TABLE + FRAG_TOC, toc);
    wr(ctx, EH_FRAGMENT_TABLE + FRAG_ACTIVE, 1);
}

/** InitPeripherals() - give each of the four Ninja peripherals its info block (peripheral k's info pointer = the
 * k-th 0x78-byte block at 0x8053D870), then read the pads once (PADRead into the PADStatus[4] array). r3 = PADRead's
 * result. Host side effect: PADRead reads the controllers. Original 0x8038D168 PSO3_Nj_InitPeripherals
 * (16-byte frame), 21 instr. */
void port_Nj_InitPeripherals(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    port_frame_enter(ctx, 0x10);
    for (u32 k = 0; k < 4; k++)
        wr(ctx, NJ_PERI + k * PERI_BYTES + PERI_INFO, NJ_PERI_INFO + k * PERI_INFO_BYTES);
    ctx->gpr[4] = NJ_PERI_INFO;
    ctx->gpr[0] = NJ_PERI_INFO + 3 * PERI_INFO_BYTES;
    guest_call(ctx, FN_PADREAD, PAD_NOW);
    ctx->lr = PSO3_Nj_InitPeripherals + 0x44;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x10);
}
