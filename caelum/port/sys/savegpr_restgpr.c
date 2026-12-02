/* msl2.c - second batch of Metrowerks CodeWarrior runtime helpers of the game's DOL, as readable C (draft).
 *
 * The float-to-unsigned conversion, the C++ array construct / destroy helpers, the pointer-to-member-function call
 * and the compiler's register save / restore entries (_savegpr_N / _restgpr_N).  Everything works on guest memory
 * through the generic mem_read/mem_write accessors (these helpers can be handed pointers outside cached RAM).
 * See port.h and PORT_BRIEF.md for the rules of a port.
 *
 * C++ array helpers: the original keeps its loop state (base, element size, count, destructor, running index) in
 * its own frame words and RE-READS them after every constructor call; the port does the same, so the frame
 * words and the callee-saved registers the callees spill stay identical (the registers the original uses
 * (r26..r31) hold the original's values around each call and are restored on return).
 */

#include "port.h"

/* Guest memory through the generic accessors (DolRecomp core/cpu.h), not port.h's g_* (PORT_BRIEF lesson 8) */
static inline u32 read_u32(CPUState* c, u32 a) { return mem_read32(c, a); }
static inline u32 read_u8(CPUState* c, u32 a) { return mem_read8(c, a); }
static inline void write_u32(CPUState* c, u32 a, u32 v) { mem_write32(c, a, v); }
static inline void write_u8(CPUState* c, u32 a, u32 v) { mem_write8(c, a, (u8)v); }
#define g_u8  read_u8
#define g_u32 read_u32
#define g_w8  write_u8
#define g_w32 write_u32

static const u32 K_OperatorDelete = PSO3_OperatorDelete_800A546C;      /* PSO3_OperatorDelete(block) */
static const u32 K_CvtConsts      = G_CVT_CONSTS;      /* three doubles: 0.0, 2^32 (+8), 2^31 (+0x10) */

/* offsets inside the G_CVT_CONSTS table (doubles: 0.0 at +0, 2^32 at +8, 2^31 at +0x10) */
enum { CVT_TWO32 = 0x08, CVT_TWO31 = 0x10 };
/* __cvt_fp2unsigned frame slots: the fctiwz result double (high word, then low word that is read back) */
enum { STK_CVT_DOUBLE_HI = 0x08, STK_CVT_DOUBLE_LO = 0x0C };
#define CVT_SATURATED   0xFFFFFFFFu   /* result for x >= 2^32 or NaN */
#define CVT_SIGN_BIT    0x80000000u   /* added back after converting x - 2^31 */

/* PTMF record fields (pointer to member function, see __ptmf_scall) */
enum { PTMF_DELTA = 0x00, PTMF_INDEX = 0x04, PTMF_FUNC_OR_VPTR = 0x08 };
/* __construct_new_array block header: element size, count, then padding up to the first element */
enum { NEWARR_SIZE = 0x00, NEWARR_COUNT = 0x04, NEWARR_HEADER = 0x10 };
/* in __destroy_new_array the header sits just before `first`: size at first-0x10, count at first-0xC */
enum { NEWARR_BACK_SIZE = 0x10, NEWARR_BACK_COUNT = 0x0C };

static inline f64 msl2_f64_bits(u64 bits) { union { u64 u; f64 d; } x; x.u = bits; return x.d; }
static inline u64 msl2_bits_f64(f64 d) { union { f64 d; u64 u; } x; x.d = d; return x.u; }
static inline f64 msl2_f64_at(CPUState* c, u32 a) { return msl2_f64_bits(((u64)mem_read32(c, a) << 32) | mem_read32(c, a + 4)); }

/* ======================================================================================================
 * 0x803406D8 __cvt_fp2unsigned (34 instr) - double (f1) -> u32 (r3), the C cast `(unsigned)x`.
 *   x < 0.0                      -> 0           (the compare is false for NaN, so NaN does not give 0)
 *   x >= 2^32, or NaN            -> 0xFFFFFFFF
 *   2^31 <= x < 2^32             -> fctiwz(x - 2^31) + 0x80000000
 *   0 <= x < 2^31                -> fctiwz(x)
 * The fctiwz result double is stored at frame offset 8 (frame 0x10) and its low word read back from offset 0xC; those
 * two stack words stay behind as data.  fctiwz is the recompiler's own ppc_fctiw (it also updates FPSCR).
 * ====================================================================================================== */
void port_cvt_fp2unsigned(CPUState* ctx) {
    const f64 x = ctx->fpr[1];
    const f64 zero = msl2_f64_at(ctx, K_CvtConsts);
    const f64 two32 = msl2_f64_at(ctx, K_CvtConsts + CVT_TWO32);
    const f64 two31 = msl2_f64_at(ctx, K_CvtConsts + CVT_TWO31);
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 r3 = 0;
    ctx->gpr[4] = K_CvtConsts;
    ctx->fpr[0] = zero; ctx->fpr[3] = two32; ctx->fpr[4] = two31;       /* f0 / f3 / f4 as the original leaves them */
    if (!(x < zero)) {                                  /* negative: result 0 */
        r3 = CVT_SATURATED;
        if (x < two32) {                                /* NaN and >= 2^32 keep -1 */
            const int high = !(x < two31);              /* >= 2^31: subtract 2^31 first */
            u64 conv;
            ctx->fpr[2] = x;
            if (high) ctx->fpr[2] = x - two31;
            if (ppc_fctiw(ctx, ctx->fpr[2], true, &conv)) ctx->fpr[2] = msl2_f64_bits(conv);
            const u64 st = msl2_bits_f64(ctx->fpr[2]);
            g_w32(ctx, sp + STK_CVT_DOUBLE_HI, (u32)(st >> 32));        /* stfd f2, 8(r1) */
            g_w32(ctx, sp + STK_CVT_DOUBLE_LO, (u32)st);
            r3 = g_u32(ctx, sp + STK_CVT_DOUBLE_LO);                   /* lwz r3, 0xC(r1) */
            if (high) r3 += CVT_SIGN_BIT;
        }
    }
    port_frame_leave(ctx, 0x10);
    ctx->gpr[3] = r3;
}

/* ======================================================================================================
 * 0x803402AC __copy (12 instr) - __copy(dst, src, n): byte copy, ascending, one byte at a time (read then write).
 *   dst == NULL or n == 0: nothing.
 * ====================================================================================================== */
void port_copy(CPUState* ctx) {
    u32 dst = ctx->gpr[3], src = ctx->gpr[4], n = ctx->gpr[5];
    if (dst == 0 || n == 0) return;
    u32 d = dst, byte = 0;
    do {
        byte = g_u8(ctx, src);
        n--;
        src++;
        g_w8(ctx, d, byte);
        d++;
    } while (n != 0);
    ctx->gpr[0] = byte; ctx->gpr[4] = src; ctx->gpr[5] = 0; ctx->gpr[6] = d;
}

/* ======================================================================================================
 * The array construct helpers.  Frame words (offsets from the frame base sp):
 *   +8 first element, +0xC element size, +0x10 element count, +0x14 destructor (or 0), +0x18 running index.
 * ====================================================================================================== */
enum { ARR_BASE = 0x08, ARR_SIZE = 0x0C, ARR_COUNT = 0x10, ARR_DTOR = 0x14, ARR_INDEX = 0x18 };

/* the shared body of __construct_array / __construct_new_array once the frame words are written: construct elements
 * with ctor(elem, 1) while index < count.  The cleanup after the loop (index < the stored count and a destructor
 * present: destroy elements index-1..0 backwards with dtor(elem, -1)) is the original's, kept exact although the
 * construction loop itself only ends at index >= count.  rctor / rsize / rcur / rcount are the register numbers the
 * original keeps ctor, element size, current element and count in; r3 is the value r3 holds on entry. Returns r3. */
static u32 msl2_construct_loop(CPUState* ctx, u32 sp, u32 rctor, u32 rsize, u32 rcur, u32 rcount, u32 r3) {
    const u32 ctor = ctx->gpr[rctor];
    u32 index;
    for (;;) {
        index = g_u32(ctx, sp + ARR_INDEX);
        if (!(index < ctx->gpr[rcount])) break;
        ctx->gpr[12] = ctor;                                    /* mr r12, ctor ; mtctr ; bctrl */
        guest_call(ctx, ctor, ctx->gpr[rcur], 1);
        r3 = g_u32(ctx, sp + ARR_INDEX);
        ctx->gpr[rcur] += ctx->gpr[rsize];
        g_w32(ctx, sp + ARR_INDEX, r3 + 1);
    }
    if (index >= g_u32(ctx, sp + ARR_COUNT)) return r3;
    if (g_u32(ctx, sp + ARR_DTOR) == 0) return r3;
    ctx->gpr[rcount] = g_u32(ctx, sp + ARR_SIZE);               /* r31 = element size from now on */
    ctx->gpr[rcur] = g_u32(ctx, sp + ARR_BASE) + ctx->gpr[rcount] * index;
    while (g_u32(ctx, sp + ARR_INDEX) != 0) {
        const u32 dtor = g_u32(ctx, sp + ARR_DTOR);
        ctx->gpr[12] = dtor;
        ctx->gpr[rcur] -= ctx->gpr[rcount];
        guest_call(ctx, dtor, ctx->gpr[rcur], 0xFFFFFFFFu);
        r3 = g_u32(ctx, sp + ARR_INDEX);
        g_w32(ctx, sp + ARR_INDEX, r3 - 1);
    }
    return r3;
}

/* 0x803403D0 __construct_array (62 instr) - __construct_array(base, ctor, dtor, elemSize, count): call
 * ctor(elem, 1) for each of the `count` elements, advancing by elemSize (no NULL check on ctor here: with
 * count > 0 a NULL ctor is called like any address).  Frame 0x30; r28 = ctor, r29 = size, r30 = current, r31 = count. */
void port_construct_array(CPUState* ctx) {
    const u32 base = ctx->gpr[3], ctor = ctx->gpr[4], dtor = ctx->gpr[5], size = ctx->gpr[6], count = ctx->gpr[7];
    u32 keep[4], r3;
    for (int i = 0; i < 4; i++) keep[i] = ctx->gpr[28 + i];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[31] = count; ctx->gpr[29] = size; ctx->gpr[30] = base; ctx->gpr[28] = ctor;
    g_w32(ctx, sp + ARR_INDEX, count);                               /* overwritten below */
    g_w32(ctx, sp + ARR_BASE, base);
    g_w32(ctx, sp + ARR_SIZE, size);
    g_w32(ctx, sp + ARR_COUNT, count);
    g_w32(ctx, sp + ARR_DTOR, dtor);
    g_w32(ctx, sp + ARR_INDEX, 0);
    r3 = msl2_construct_loop(ctx, sp, 28, 29, 30, 31, base);
    for (int i = 0; i < 4; i++) ctx->gpr[28 + i] = keep[i];
    port_frame_leave(ctx, 0x30);
    ctx->gpr[3] = r3;
}

/* 0x80340580 __construct_new_array (64 instr) - __construct_new_array(block, ctor, dtor, elemSize, count): `block` is
 * the raw allocation (NULL: returns 0).  Stores the element size at block+0 and the count at block+4; the elements
 * start at block+0x10 (returned in r3).  With ctor != NULL it runs the same construct loop as __construct_array on
 * them (ctor(elem, 1)).  Frame 0x40; r27 = ctor, r28 = size, r29 = first element, r30 = current, r31 = count. */
void port_construct_new_array(CPUState* ctx) {
    const u32 block = ctx->gpr[3], ctor = ctx->gpr[4], dtor = ctx->gpr[5], size = ctx->gpr[6], count = ctx->gpr[7];
    if (block == 0) { ctx->gpr[3] = 0; return; }                /* the original leaves before touching its frame words */
    u32 keep[5];
    for (int i = 0; i < 5; i++) keep[i] = ctx->gpr[27 + i];
    const u32 sp = port_frame_enter(ctx, 0x40);
    const u32 first = block + NEWARR_HEADER;
    ctx->gpr[27] = ctor; ctx->gpr[28] = size; ctx->gpr[29] = first; ctx->gpr[31] = count;
    g_w32(ctx, block + NEWARR_SIZE, size);
    g_w32(ctx, block + NEWARR_COUNT, count);
    if (ctor != 0) {
        g_w32(ctx, sp + ARR_INDEX, count);                           /* overwritten below */
        ctx->gpr[30] = first;
        g_w32(ctx, sp + ARR_BASE, first);
        g_w32(ctx, sp + ARR_SIZE, size);
        g_w32(ctx, sp + ARR_COUNT, count);
        g_w32(ctx, sp + ARR_DTOR, dtor);
        g_w32(ctx, sp + ARR_INDEX, 0);
        msl2_construct_loop(ctx, sp, 27, 28, 30, 31, first);
    }
    for (int i = 0; i < 5; i++) ctx->gpr[27 + i] = keep[i];
    port_frame_leave(ctx, 0x40);
    ctx->gpr[3] = first;
}

/* 0x803402DC __destroy_new_array (31 instr) - __destroy_new_array(first, dtor): `first` = the element pointer that
 * __construct_new_array returned (NULL: nothing, r3 unchanged).  With dtor != NULL: reads the element size at
 * first-0x10 and the count at first-0xC and calls dtor(elem, -1) for the elements last to first (elem = end - size
 * each time).  Then frees the raw block with PSO3_OperatorDelete(first - 0x10); r3 = its result.  Frame 0x20 (no
 * locals, so no frame is opened here); r26..r31 are the original's registers. */
void port_destroy_new_array(CPUState* ctx) {
    const u32 first = ctx->gpr[3], dtor = ctx->gpr[4];
    if (first == 0) return;
    u32 keep[6];
    for (int i = 0; i < 6; i++) keep[i] = ctx->gpr[26 + i];
    ctx->gpr[26] = first; ctx->gpr[27] = dtor;
    if (dtor != 0) {
        ctx->gpr[29] = g_u32(ctx, first - NEWARR_BACK_SIZE);                /* element size */
        ctx->gpr[31] = 0;
        ctx->gpr[30] = g_u32(ctx, first - NEWARR_BACK_COUNT);                 /* element count */
        ctx->gpr[28] = first + ctx->gpr[29] * ctx->gpr[30];     /* one past the last element */
        while (ctx->gpr[31] < ctx->gpr[30]) {
            ctx->gpr[28] -= ctx->gpr[29];
            ctx->gpr[12] = dtor;
            guest_call(ctx, dtor, ctx->gpr[28], 0xFFFFFFFFu);
            ctx->gpr[31]++;
        }
    }
    const u32 r3 = guest_call(ctx, K_OperatorDelete, first - NEWARR_HEADER);
    for (int i = 0; i < 6; i++) ctx->gpr[26 + i] = keep[i];
    ctx->gpr[3] = r3;
}

/* ======================================================================================================
 * 0x803406B0 __ptmf_scall (10 instr) - call through a pointer to member function; r12 = the PTMF record
 * { +0 this-delta, +4 vtable index (a byte offset into the vtable; negative = non-virtual), +8 function address, or
 * the vtable-pointer offset in the object when virtual }, r3 = this, r4..r10 the call's arguments.
 *   this += delta;  target = (index < 0) ? record[8] : *(*(this + record[8]) + index)
 * then a tail branch (bctr) to the target with r12 = target.  Port: guest_call of the target with r3 adjusted and
 * r4..r10 unchanged; its results (r3/r4, f1) stay in the registers.  NOTE the callee runs with LR = the host's call
 * sentinel instead of the original caller's return address.
 * ====================================================================================================== */
void port_ptmf_scall(CPUState* ctx) {
    const u32 rec = ctx->gpr[12];
    const u32 delta = g_u32(ctx, rec + PTMF_DELTA);
    const s32 index = (s32)g_u32(ctx, rec + PTMF_INDEX);
    u32 target = g_u32(ctx, rec + PTMF_FUNC_OR_VPTR);
    const u32 self = ctx->gpr[3] + delta;
    ctx->gpr[0] = delta;
    ctx->gpr[11] = (u32)index;
    ctx->gpr[3] = self;
    if (index >= 0) {
        target = g_u32(ctx, self + target);                     /* vtable pointer */
        target = g_u32(ctx, target + (u32)index);               /* the virtual function */
    }
    ctx->gpr[12] = target;
    ctx->gpr[3] = guest_call(ctx, target, self, ctx->gpr[4], ctx->gpr[5], ctx->gpr[6], ctx->gpr[7], ctx->gpr[8], ctx->gpr[9], ctx->gpr[10]);
}

/* ======================================================================================================
 * The compiler's register save / restore entries.  One run of stores (0x803407CC..0x80340810, then blr) and one of
 * loads (0x80340818..0x8034085C, then blr); entry rN (N = 14..31) starts at the instruction for rN, so it stores (loads)
 * rN..r31 at r11 + 4*N - 0x80 (r14 at r11-0x48 ... r31 at r11-4) and returns.
 * ====================================================================================================== */
static void msl2_savegpr(CPUState* ctx, u32 first) {
    for (u32 r = first; r <= 31; r++) g_w32(ctx, ctx->gpr[11] + 4 * r - 0x80u, ctx->gpr[r]);
}
static void msl2_restgpr(CPUState* ctx, u32 first) {
    for (u32 r = first; r <= 31; r++) ctx->gpr[r] = g_u32(ctx, ctx->gpr[11] + 4 * r - 0x80u);
}

/* 0x803407CC _savegpr_14: stores r14..r31 */
void port_savegpr_14(CPUState* ctx) { msl2_savegpr(ctx, 14); }
/* 0x803407D0 _savegpr_15: stores r15..r31 */
void port_savegpr_15(CPUState* ctx) { msl2_savegpr(ctx, 15); }
/* 0x803407D4 _savegpr_16: stores r16..r31 */
void port_savegpr_16(CPUState* ctx) { msl2_savegpr(ctx, 16); }
/* 0x803407D8 _savegpr_17: stores r17..r31 */
void port_savegpr_17(CPUState* ctx) { msl2_savegpr(ctx, 17); }
/* 0x803407DC _savegpr_18: stores r18..r31 */
void port_savegpr_18(CPUState* ctx) { msl2_savegpr(ctx, 18); }
/* 0x803407E0 _savegpr_19: stores r19..r31 */
void port_savegpr_19(CPUState* ctx) { msl2_savegpr(ctx, 19); }
/* 0x803407E4 _savegpr_20: stores r20..r31 */
void port_savegpr_20(CPUState* ctx) { msl2_savegpr(ctx, 20); }
/* 0x803407E8 _savegpr_21: stores r21..r31 */
void port_savegpr_21(CPUState* ctx) { msl2_savegpr(ctx, 21); }
/* 0x803407EC _savegpr_22: stores r22..r31 */
void port_savegpr_22(CPUState* ctx) { msl2_savegpr(ctx, 22); }
/* 0x803407F0 _savegpr_23: stores r23..r31 */
void port_savegpr_23(CPUState* ctx) { msl2_savegpr(ctx, 23); }
/* 0x803407F4 _savegpr_24: stores r24..r31 */
void port_savegpr_24(CPUState* ctx) { msl2_savegpr(ctx, 24); }
/* 0x803407F8 _savegpr_25: stores r25..r31 */
void port_savegpr_25(CPUState* ctx) { msl2_savegpr(ctx, 25); }
/* 0x803407FC _savegpr_26: stores r26..r31 */
void port_savegpr_26(CPUState* ctx) { msl2_savegpr(ctx, 26); }
/* 0x80340800 _savegpr_27: stores r27..r31 */
void port_savegpr_27(CPUState* ctx) { msl2_savegpr(ctx, 27); }
/* 0x80340804 _savegpr_28: stores r28..r31 */
void port_savegpr_28(CPUState* ctx) { msl2_savegpr(ctx, 28); }
/* 0x80340808 _savegpr_29: stores r29..r31 */
void port_savegpr_29(CPUState* ctx) { msl2_savegpr(ctx, 29); }
/* 0x8034080C _savegpr_30: stores r30..r31 */
void port_savegpr_30(CPUState* ctx) { msl2_savegpr(ctx, 30); }
/* 0x80340810 _savegpr_31: stores r31..r31 */
void port_savegpr_31(CPUState* ctx) { msl2_savegpr(ctx, 31); }

/* 0x80340818 _restgpr_14: loads r14..r31 */
void port_restgpr_14(CPUState* ctx) { msl2_restgpr(ctx, 14); }
/* 0x8034081C _restgpr_15: loads r15..r31 */
void port_restgpr_15(CPUState* ctx) { msl2_restgpr(ctx, 15); }
/* 0x80340820 _restgpr_16: loads r16..r31 */
void port_restgpr_16(CPUState* ctx) { msl2_restgpr(ctx, 16); }
/* 0x80340824 _restgpr_17: loads r17..r31 */
void port_restgpr_17(CPUState* ctx) { msl2_restgpr(ctx, 17); }
/* 0x80340828 _restgpr_18: loads r18..r31 */
void port_restgpr_18(CPUState* ctx) { msl2_restgpr(ctx, 18); }
/* 0x8034082C _restgpr_19: loads r19..r31 */
void port_restgpr_19(CPUState* ctx) { msl2_restgpr(ctx, 19); }
/* 0x80340830 _restgpr_20: loads r20..r31 */
void port_restgpr_20(CPUState* ctx) { msl2_restgpr(ctx, 20); }
/* 0x80340834 _restgpr_21: loads r21..r31 */
void port_restgpr_21(CPUState* ctx) { msl2_restgpr(ctx, 21); }
/* 0x80340838 _restgpr_22: loads r22..r31 */
void port_restgpr_22(CPUState* ctx) { msl2_restgpr(ctx, 22); }
/* 0x8034083C _restgpr_23: loads r23..r31 */
void port_restgpr_23(CPUState* ctx) { msl2_restgpr(ctx, 23); }
/* 0x80340840 _restgpr_24: loads r24..r31 */
void port_restgpr_24(CPUState* ctx) { msl2_restgpr(ctx, 24); }
/* 0x80340844 _restgpr_25: loads r25..r31 */
void port_restgpr_25(CPUState* ctx) { msl2_restgpr(ctx, 25); }
/* 0x80340848 _restgpr_26: loads r26..r31 */
void port_restgpr_26(CPUState* ctx) { msl2_restgpr(ctx, 26); }
/* 0x8034084C _restgpr_27: loads r27..r31 */
void port_restgpr_27(CPUState* ctx) { msl2_restgpr(ctx, 27); }
/* 0x80340850 _restgpr_28: loads r28..r31 */
void port_restgpr_28(CPUState* ctx) { msl2_restgpr(ctx, 28); }
/* 0x80340854 _restgpr_29: loads r29..r31 */
void port_restgpr_29(CPUState* ctx) { msl2_restgpr(ctx, 29); }
/* 0x80340858 _restgpr_30: loads r30..r31 */
void port_restgpr_30(CPUState* ctx) { msl2_restgpr(ctx, 30); }
/* 0x8034085C _restgpr_31: loads r31..r31 */
void port_restgpr_31(CPUState* ctx) { msl2_restgpr(ctx, 31); }
