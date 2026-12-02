/* l8c - logic batch 8, part c (2026-11-23): three MSL / fdlibm math helpers and five ASK IME library functions.
 *
 *   0x8034C418  frexp(x, &e)         0x8034C4A4  ldexp(x, n) (fdlibm scalbn)     0x8034C668  modf(x, &ip)
 *   0x80394FB4  Ime_ResetAll(&path)  0x8039531C  Ime_Open()
 *   0x80395C28  Ime_Cmd20(a, b)      0x80395C5C  Ime_Cmd1C()                     0x80395EEC  Ime_ResetState(mode)
 *
 * Vendor code (PORT_BRIEF_SDK.md): guest memory through mem_readN / mem_writeN, r3 and f1 left as the originals leave
 * them, frames and the stack words of the originals mirrored (the math functions are leaves that pass doubles
 * through their frame to get at the IEEE words), LR and the callee-saved registers mirrored around calls.
 */
#include "port.h"

static inline void write_u8(CPUState* c, u32 a, u32 v) { mem_write8(c, a, (u8)v); }
static inline void write_u16(CPUState* c, u32 a, u32 v) { mem_write16(c, a, (u16)v); }
static inline u32 read_u32(CPUState* c, u32 a) { return mem_read32(c, a); }
static inline void write_u32(CPUState* c, u32 a, u32 v) { mem_write32(c, a, v); }

static inline u64 d_bits(f64 d) { union { f64 d; u64 u; } x = { d }; return x.u; }
static inline f64 d_from(u64 u) { union { u64 u; f64 d; } x = { u }; return x.d; }
static inline f64 lfd_at(CPUState* ctx, u32 a) { return d_from(((u64)mem_read32(ctx, a) << 32) | mem_read32(ctx, a + 4)); }
static inline void stfd_at(CPUState* ctx, u32 a, f64 v) {
    const u64 u = d_bits(v);
    mem_write32(ctx, a, (u32)(u >> 32));
    mem_write32(ctx, a + 4, (u32)u);
}
static inline f64 K(CPUState* ctx, u32 neg_off) { return lfd_at(ctx, GUEST_R2 - neg_off); }

/* ======================================================================================================
 * fdlibm math
 * ====================================================================================================== */

enum {
    KO_TWO54  = 0x24E8,   /* frexp's 2^54 */
    KO_ZERO   = 0x24E0,   /* scalbn: 0.0 */
    KO_TWO54B = 0x24D8,   /* scalbn: 2^54 */
    KO_TINY   = 0x24D0,   /* scalbn: 1e-300 */
    KO_HUGE   = 0x24C8,   /* scalbn: 1e+300 */
    KO_TWOM54 = 0x24C0,   /* scalbn: 2^-54 */
};
static const u32 FN_COPYSIGN = 0x8034C1D4u;   /* copysign(x, y) */

/** frexp(x, eptr) - fdlibm s_frexp.c: splits x into a mantissa in [0.5, 1) (returned) and a power of two (*eptr).
 * *eptr = 0 and x is returned for zero, infinity and NaN; a subnormal is first scaled by 2^54.  *eptr is written 0
 * first and read back for the final sum, as the original does.  r3 stays eptr.  Original 0x8034C418 (35 instr,
 * leaf, 16-byte frame: x in its frame at +8). */
void port_frexp(CPUState* ctx)
{
    const u32 eptr = ctx->gpr[3];
    const u32 sp = ctx->gpr[1] - 0x10;
    write_u32(ctx, sp, ctx->gpr[1]);                              /* back chain */
    stfd_at(ctx, sp + 8, ctx->fpr[1]);
    u32 hx = read_u32(ctx, sp + 8);
    write_u32(ctx, eptr, 0);
    u32 ix = hx & 0x7FFFFFFFu;
    const u32 lx = read_u32(ctx, sp + 12);
    if ((s32)ix >= 0x7FF00000 || (ix | lx) == 0) {           /* inf, NaN or zero: returned as is */
        ctx->fpr[1] = lfd_at(ctx, sp + 8);
        return;
    }
    if ((s32)ix < 0x00100000) {                              /* subnormal: scale up by 2^54 */
        write_u32(ctx, eptr, (u32)-54);
        stfd_at(ctx, sp + 8, ctx->fpr[1] * K(ctx, KO_TWO54));
        hx = read_u32(ctx, sp + 8);
        ix = hx & 0x7FFFFFFFu;
    }
    const u32 e0 = read_u32(ctx, eptr);                          /* read back before the frame store, as the original */
    const s32 e = (s32)ix >> 20;
    write_u32(ctx, sp + 8, (hx & 0x800FFFFFu) | 0x3FE00000u);     /* exponent of 0.5, sign and mantissa kept */
    write_u32(ctx, eptr, (u32)e + e0 - 0x3FEu);
    ctx->fpr[1] = lfd_at(ctx, sp + 8);
}

/** ldexp(x, n) - fdlibm s_scalbn.c (x * 2^n by exponent arithmetic): NaN, infinity and zero are returned as is
 * (first an inline fpclassify, then a compare with 0.0); subnormals are scaled by 2^54 first (n < -50000 then gives
 * tiny * x).  Overflow returns huge * copysign(huge, x), underflow below 2^-54 tiny * copysign(tiny, x) (huge for
 * n > 50000), a subnormal result is built with exponent + 54 and multiplied by 2^-54.  r3 is n, or hx & 0x800FFFFF
 * when the result's high word is assembled, or copysign's r3 after a copysign call.  Original 0x8034C4A4 (113 instr,
 * 32-byte frame: x stored at +0x10 and +8). */
void port_ldexp(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    const s32 n = (s32)ctx->gpr[3];
    const f64 x = ctx->fpr[1];
    const u32 sp = port_frame_enter(ctx, 0x20);
    stfd_at(ctx, sp + 0x10, x);
    stfd_at(ctx, sp + 8, x);

    /* inline fpclassify: 1 NaN, 2 infinite, 3 zero, 4 normal, 5 subnormal */
    const u32 hx0 = read_u32(ctx, sp + 0x10), exp0 = hx0 & 0x7FF00000u;
    const int nonzero_frac = (hx0 & 0x000FFFFFu) != 0 || read_u32(ctx, sp + 0x14) != 0;
    int cls;
    if (exp0 == 0x7FF00000u) cls = nonzero_frac ? 1 : 2;
    else if (exp0 == 0) cls = nonzero_frac ? 5 : 3;
    else cls = 4;

    f64 r = x;
    if (cls > 2 && K(ctx, KO_ZERO) != x) {
        u32 hx = read_u32(ctx, sp + 8);
        const u32 lx = read_u32(ctx, sp + 12);
        s32 k = (s32)((hx >> 20) & 0x7FFu);
        int done = 0;
        if (k == 0) {                                        /* subnormal */
            if (((hx & 0x7FFFFFFFu) | lx) == 0) { done = 1; }  /* +-0 (not reached: caught above) */
            else {
                const f64 xs = lfd_at(ctx, sp + 8) * K(ctx, KO_TWO54B);
                stfd_at(ctx, sp + 8, xs);
                hx = read_u32(ctx, sp + 8);
                k = (s32)((hx >> 20) & 0x7FFu) - 54;
                if (n < -50000) { r = K(ctx, KO_TINY) * xs; done = 1; }   /* underflow */
            }
        }
        if (!done) {
            if (k == 0x7FF) {                                /* NaN or inf (not reached) */
                const f64 v = lfd_at(ctx, sp + 8);
                r = v + v;
            } else {
                k = (s32)((u32)k + (u32)n);
                if (k > 0x7FE) {                             /* overflow */
                    ctx->fpr[1] = K(ctx, KO_HUGE);
                    ctx->fpr[2] = lfd_at(ctx, sp + 8);
                    guest_call(ctx, FN_COPYSIGN);
                    ctx->lr = 0x8034C5C4u;
                    r = K(ctx, KO_HUGE) * ctx->fpr[1];
                } else if (k > 0) {                          /* normal result */
                    ctx->gpr[3] = hx & 0x800FFFFFu;
                    write_u32(ctx, sp + 8, ctx->gpr[3] | ((u32)k << 20));
                    r = lfd_at(ctx, sp + 8);
                } else if (k <= -54) {
                    if (n > 50000) {                         /* integer overflow in n + k: overflow */
                        ctx->fpr[1] = K(ctx, KO_HUGE);
                        ctx->fpr[2] = lfd_at(ctx, sp + 8);
                        guest_call(ctx, FN_COPYSIGN);
                        ctx->lr = 0x8034C614u;
                        r = K(ctx, KO_HUGE) * ctx->fpr[1];
                    } else {                                 /* underflow */
                        ctx->fpr[1] = K(ctx, KO_TINY);
                        ctx->fpr[2] = lfd_at(ctx, sp + 8);
                        guest_call(ctx, FN_COPYSIGN);
                        ctx->lr = 0x8034C62Cu;
                        r = K(ctx, KO_TINY) * ctx->fpr[1];
                    }
                } else {                                     /* subnormal result */
                    ctx->gpr[3] = hx & 0x800FFFFFu;
                    write_u32(ctx, sp + 8, ctx->gpr[3] | ((u32)(k + 54) << 20));
                    r = K(ctx, KO_TWOM54) * lfd_at(ctx, sp + 8);
                }
            }
        }
    }
    ctx->fpr[1] = r;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x20);
}

/** modf(x, iptr) - fdlibm s_modf.c: *iptr = the integral part of x (rounded toward zero), returns the fraction with
 * x's sign.  |x| < 1: *iptr = +-0, returns x.  Integral x (including |x| >= 2^52, infinity and NaN): *iptr = x,
 * returns +-0 (built in the frame).  Otherwise *iptr = x with the fraction bits cleared, returns x - *iptr (read
 * back from iptr).  r3 stays iptr.  Original 0x8034C668 (63 instr, leaf, 16-byte frame). */
void port_modf(CPUState* ctx)
{
    const u32 iptr = ctx->gpr[3];
    const f64 x = ctx->fpr[1];
    const u32 sp = ctx->gpr[1] - 0x10;
    write_u32(ctx, sp, ctx->gpr[1]);                              /* back chain */
    stfd_at(ctx, sp + 8, x);
    const u32 hx = read_u32(ctx, sp + 8), lx = read_u32(ctx, sp + 12);
    const s32 j0 = (s32)((hx >> 20) & 0x7FFu) - 0x3FF;       /* unbiased exponent */
    int integral;
    u32 i;
    if (j0 < 20) {                                           /* the integer part is in the high word */
        if (j0 < 0) {                                        /* |x| < 1 */
            write_u32(ctx, iptr, hx & 0x80000000u);
            write_u32(ctx, iptr + 4, 0);
            return;                                          /* f1 is still x */
        }
        i = 0x000FFFFFu >> j0;
        integral = ((hx & i) | lx) == 0;
        if (!integral) {
            write_u32(ctx, iptr, hx & ~i);
            write_u32(ctx, iptr + 4, 0);
            ctx->fpr[1] = x - lfd_at(ctx, iptr);
            return;
        }
    } else if (j0 > 51) {                                    /* no fraction bits (or inf / NaN) */
        integral = 1;
    } else {                                                 /* the fraction ends in the low word */
        i = 0xFFFFFFFFu >> (j0 - 20);
        integral = (lx & i) == 0;
        if (!integral) {
            write_u32(ctx, iptr, hx);
            write_u32(ctx, iptr + 4, lx & ~i);
            ctx->fpr[1] = x - lfd_at(ctx, iptr);
            return;
        }
    }
    /* integral: *iptr = x, return +-0 */
    write_u32(ctx, sp + 8, hx & 0x80000000u);
    write_u32(ctx, sp + 12, 0);
    stfd_at(ctx, iptr, x);
    ctx->fpr[1] = lfd_at(ctx, sp + 8);
}

/* ======================================================================================================
 * ASK IME library
 * ====================================================================================================== */

/* Small-data globals (r13 - offset) of the IME library. */
enum {
    IME_SD_READY = 0x30F4,
    IME_SD_OPENED = 0x30EC,
    IME_SD_DICT_HANDLE = 0x301C,
    IME_SD_OPEN_ARG = 0x3028,
    IME_SD_HDR_PTR = 0x30FC,
    IME_SD_POOL_DIRTY = 0x3078,
    IME_SD_WORD = 0x302C,
    IME_SD_MODE = 0x3044,
    IME_SD_MODE1_FLAG = 0x30D8,
    IME_SD_U16_4000 = 0x3040,
    IME_SD_LIST_A3 = 0x3054,
    IME_SD_LIST_A2 = 0x3050,
    IME_SD_LIST_A1 = 0x304C,
    IME_SD_LIST_A0 = 0x3048,
    IME_SD_LIST_B1 = 0x305C,
    IME_SD_LIST_B0 = 0x3058,
    IME_SD_LIST_C1 = 0x3068,
    IME_SD_LIST_C0 = 0x3064,
    IME_SD_LIST_CLEARED = 0x3060,
    IME_SD_ZERO_B = 0x3100,       /* same word ask_ime.c calls G_ASK_ZERO_B */
    IME_SD_WORD_3020 = 0x3020,    /* word returned by Ime_GetWord (ask_ime.c: G_IME_WORD_3020) */
    IME_SD_HDR_34_A = 0x3024,     /* dictionary header size field at +0x34 (ask_ime.c: G_ASK_HDR_34_A) */
};

static const u32 FN_STRCPY        = SDK_strcpy;
static const u32 FN_IME_DISPATCH  = 0x80395A30u;   /* Ime_Dispatch(block): runs command block word 0 */
static const u32 FN_IME_START     = 0x8039FD04u;   /* Ime_Start(path) -> result code (-7 = ...) */
static const u32 FN_IME_RESET     = 0x80395EECu;   /* Ime_ResetState(mode), ported below */
static const u32 FN_IME_GETWORD   = 0x8039E1B4u;   /* -> the word at r13-0x3020 */
static const u32 FN_IME_NODEPOOL  = 0x8039C404u;   /* build the node pool's free list */
static const u32 FN_IME_INITCTX   = 0x8039A310u;   /* initialise all 80 input contexts */
static const u32 FN_IME_RESETCTX  = 0x8039A2A4u;   /* reset input contexts [first, last) with a keep flag */
static const u32 FN_IME_CLEARFLAG = 0x8039D704u;   /* byte 0x8053DB58 = 0 */

static const u32 K_IME_BUF_A     = G_IME_FLAG_B58;    /* two adjacent 80-byte buffers cleared by Ime_ResetAll */
static const u32 K_IME_BUF_B     = G_IME_BUF_B;
static const u32 K_IME_PATH      = G_IME_PATH;    /* dictionary path copy (Ime_Open passes it to Ime_Start) */
static const u32 K_IME_HDR_4E    = G_IME_HDR_4E;    /* dictionary header (0x80541984) + 0x4E */
static const u32 K_IME_STR_DST1  = G_IME_STR_DST1;
static const u32 K_IME_STR_SRC1  = G_IME_STR_SRC1;    /* = r2 - 0x1E38, a string in the constant pool */
static const u32 K_IME_STR_DST2  = G_IME_STR_DST2;
static const u32 K_IME_STR_SRC2  = G_IME_STR_SRC2;

/** Ime_ResetAll(cfg) - clears the two 80-byte buffers at 0x8053DB08 / 0x8053DB58 (interleaved byte stores, an
 * unrolled ctr loop of 5), copies the string *cfg (cfg word 0) to the path buffer 0x8053DC48, sets the library's
 * state words to their defaults (dictionary handle -1, open argument 0x8002, a 16-bit 0x4000, mode 0x24, ...),
 * copies two constant strings, then clears five more state words and sets r13-0x3078 = 1.  Returns 0.
 * Original 0x80394FB4 (99 instr, 32-byte frame, r30/r31 saved: r31 = 0, r30 = 1 during the calls). */
void port_Ime_ResetAll(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 cfg = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* save r31 / r30 in the frame */
    write_u32(ctx, sp + 0x1C, s31);
    write_u32(ctx, sp + 0x18, s30);
    ctx->gpr[31] = 0;
    /* clear both 80-byte buffers */
    for (u32 i = 0; i < 80; i++) {
        write_u8(ctx, K_IME_BUF_A + i, 0);
        write_u8(ctx, K_IME_BUF_B + i, 0);
    }
    ctx->ctr = 0;
    guest_call(ctx, FN_STRCPY, K_IME_PATH, read_u32(ctx, cfg));
    ctx->lr = 0x80395080u;

    /* state words to their defaults */
    ctx->gpr[30] = 1;
    write_u32(ctx, SMALL_DATA_BELOW(IME_SD_OPENED), 0);
    write_u32(ctx, SMALL_DATA_BELOW(0x30F0), 0);
    write_u32(ctx, SMALL_DATA_BELOW(IME_SD_READY), 1);
    write_u32(ctx, SMALL_DATA_BELOW(0x30F8), 0);
    write_u32(ctx, SMALL_DATA_BELOW(IME_SD_DICT_HANDLE), 0xFFFFFFFFu);                  /* dictionary handle: closed */
    write_u32(ctx, SMALL_DATA_BELOW(IME_SD_HDR_PTR), K_IME_HDR_4E);
    write_u32(ctx, SMALL_DATA_BELOW(IME_SD_ZERO_B), 0);
    write_u32(ctx, SMALL_DATA_BELOW(IME_SD_WORD_3020), 0);
    write_u32(ctx, SMALL_DATA_BELOW(IME_SD_HDR_34_A), 0);
    write_u32(ctx, SMALL_DATA_BELOW(IME_SD_OPEN_ARG), 0x8002u);                      /* dictionary open argument */
    write_u32(ctx, G_IME_INPUT_STATE, 0);
    write_u32(ctx, SMALL_DATA_BELOW(0x309C), 1);
    write_u32(ctx, SMALL_DATA_BELOW(0x30A0), 0);
    write_u32(ctx, SMALL_DATA_BELOW(0x303C), 1);
    write_u16(ctx, SMALL_DATA_BELOW(IME_SD_U16_4000), 0x4000u);
    write_u32(ctx, SMALL_DATA_BELOW(IME_SD_MODE1_FLAG), 0);
    write_u32(ctx, SMALL_DATA_BELOW(IME_SD_MODE), 0x24u);
    ctx->gpr[5] = 0x4000u;                                    /* left in r5 - r7 by the original at the call */
    ctx->gpr[6] = 0x8002u;
    ctx->gpr[7] = K_IME_HDR_4E;
    guest_call(ctx, FN_STRCPY, K_IME_STR_DST1, K_IME_STR_SRC1);
    ctx->lr = 0x803950F8u;
    guest_call(ctx, FN_STRCPY, K_IME_STR_DST2, K_IME_STR_SRC2);
    ctx->lr = 0x8039510Cu;

    write_u32(ctx, SMALL_DATA_BELOW(IME_SD_WORD), 0);
    write_u32(ctx, SMALL_DATA_BELOW(0x30DC), 0);
    write_u32(ctx, SMALL_DATA_BELOW(0x30E0), 0);
    write_u32(ctx, SMALL_DATA_BELOW(0x30E4), 0);
    write_u32(ctx, SMALL_DATA_BELOW(0x30E8), 0);
    write_u32(ctx, SMALL_DATA_BELOW(IME_SD_POOL_DIRTY), 1);                            /* node pool dirty */
    ctx->gpr[3] = 0;
    ctx->gpr[31] = s31; ctx->gpr[30] = s30;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x20);
}

/** Ime_Open() -> -1 when the library is not set up (r13-0x30F4 == 0), 1 when Ime_Start(path) returns -7, else 0
 * after Ime_ResetState(0) and r13-0x30EC = 1.  Original 0x8039531C (24 instr, 8-byte frame). */
void port_Ime_Open(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    port_frame_enter(ctx, 8);
    const u32 ready = read_u32(ctx, SMALL_DATA_BELOW(IME_SD_READY));
    ctx->gpr[0] = ready;
    if (ready == 0) {
        ctx->gpr[3] = 0xFFFFFFFFu;
    } else {
        const u32 r = guest_call(ctx, FN_IME_START, K_IME_PATH);
        ctx->lr = 0x80395348u;
        if (r == (u32)-7) {
            ctx->gpr[3] = 1;
        } else {
            guest_call(ctx, FN_IME_RESET, 0);
            ctx->lr = 0x80395360u;
            write_u32(ctx, SMALL_DATA_BELOW(IME_SD_OPENED), 1);
            ctx->gpr[3] = 0;
        }
    }
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 8);
}

/** Ime_Cmd20(a, b) -> Ime_Dispatch of the block { 0x20, a, b } built in the frame at +0x10.
 * Original 0x80395C28 (13 instr, 32-byte frame). */
void port_Ime_Cmd20(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    const u32 a = ctx->gpr[3], b = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[0] = 0x20;
    write_u32(ctx, sp + 0x10, 0x20u);
    write_u32(ctx, sp + 0x14, a);
    write_u32(ctx, sp + 0x18, b);
    guest_call(ctx, FN_IME_DISPATCH, sp + 0x10);
    ctx->lr = 0x80395C4Cu;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x20);
}

/** Ime_Cmd1C() -> Ime_Dispatch of the block { 0x1C } built in the frame at +8.
 * Original 0x80395C5C (11 instr, 16-byte frame). */
void port_Ime_Cmd1C(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[0] = 0x1C;
    write_u32(ctx, sp + 8, 0x1Cu);
    guest_call(ctx, FN_IME_DISPATCH, sp + 8);
    ctx->lr = 0x80395C78u;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x10);
}

/** Ime_ResetState(mode) - r13-0x302C = Ime_GetWord(); rebuilds the node pool and the 80 input contexts; points
 * the four list words at 0x80550490, two at 0x80550358, two at 0x80550330 and clears one; resets contexts 0..0x50
 * (keep 0); clears the flag byte.  mode 1 additionally sets r13-0x3044 = 0x23 and r13-0x30D8 = 1.  r3 is left as
 * Ime_ClearFlag's (0x80540000), or 0x23 for mode 1.  Original 0x80395EEC (41 instr, 24-byte frame, r31 = mode). */
void port_Ime_ResetState(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s31 = ctx->gpr[31];
    const u32 mode = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x18);
    write_u32(ctx, sp + 0x14, s31);
    ctx->gpr[31] = mode;
    const u32 w = guest_call(ctx, FN_IME_GETWORD, mode);      /* r3 still holds mode (unused by the callee) */
    ctx->lr = 0x80395F04u;
    write_u32(ctx, SMALL_DATA_BELOW(IME_SD_WORD), w);
    /* rebuild the node pool, then initialise the 80 input contexts */
    guest_call(ctx, FN_IME_NODEPOOL, w);
    ctx->lr = 0x80395F0Cu;
    guest_call(ctx, FN_IME_INITCTX, ctx->gpr[3]);
    ctx->lr = 0x80395F10u;

    /* point the list words at their sentinel nodes */
    const u32 la = 0x80550490u, lb = G_IME_LIST_B_SENTINEL, lc = G_IME_LIST_C_SENTINEL;
    write_u32(ctx, SMALL_DATA_BELOW(IME_SD_LIST_A3), la);
    write_u32(ctx, SMALL_DATA_BELOW(IME_SD_LIST_A2), la);
    write_u32(ctx, SMALL_DATA_BELOW(IME_SD_LIST_A1), la);
    write_u32(ctx, SMALL_DATA_BELOW(IME_SD_LIST_A0), la);
    write_u32(ctx, SMALL_DATA_BELOW(IME_SD_LIST_B1), lb);
    write_u32(ctx, SMALL_DATA_BELOW(IME_SD_LIST_B0), lb);
    write_u32(ctx, SMALL_DATA_BELOW(IME_SD_LIST_C1), lc);
    write_u32(ctx, SMALL_DATA_BELOW(IME_SD_LIST_C0), lc);
    write_u32(ctx, SMALL_DATA_BELOW(IME_SD_LIST_CLEARED), 0);
    ctx->gpr[0] = 0;
    ctx->gpr[6] = lc;                                         /* left in r6 / r7 by the original at the call */
    ctx->gpr[7] = lb;
    guest_call(ctx, FN_IME_RESETCTX, 0, 0x50, 0);
    ctx->lr = 0x80395F60u;
    guest_call(ctx, FN_IME_CLEARFLAG, ctx->gpr[3]);
    ctx->lr = 0x80395F64u;
    if (mode == 1) {
        ctx->gpr[3] = 0x23;
        write_u32(ctx, SMALL_DATA_BELOW(IME_SD_MODE), 0x23u);
        write_u32(ctx, SMALL_DATA_BELOW(IME_SD_MODE1_FLAG), 1);
    }
    ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x18);
}
