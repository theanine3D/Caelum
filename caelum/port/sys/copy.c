/* l6c - logic batch L6 (vendor / SDK functions, 2026-11-22), part c: small Metrowerks MSL C library and Dolphin SDK
 * functions as readable C working on guest memory.
 *
 *   0x80331654 CARDSetAttributes          0x80340294 __register_global_object
 *   0x80342090 __num2dec (MSL ansi_fp)    0x80342234 __num2dec_internal
 *   0x803433A8 abs
 *   0x803441E0 / 0x80344290 / 0x80344354 / 0x80344400  memcpy's four word copy helpers as entry points of their own
 *   0x80346520 sscanf                     0x803465E4 __StringRead (sscanf's character source)
 *
 * The copy helpers are the same logic as the static helpers in sys/..._msl1_runtime.c (memcpy); here they are hooks of
 * their own (other code calls them directly), so each also leaves r3 exactly as the original does.
 *
 * Memory goes through the generic accessors (mem_readN / mem_writeN of DolRecomp core/cpu.h), not port.h's g_*: library
 * code may be handed locked-cache scratchpad (0xE0000000) or uncached (0xC0000000) addresses (PORT_BRIEF lesson 8).
 */

#include "port.h"

static inline u32 read_u8(CPUState* c, u32 a) { return mem_read8(c, a); }
static inline u32 read_u16(CPUState* c, u32 a) { return mem_read16(c, a); }
static inline u32 read_u32(CPUState* c, u32 a) { return mem_read32(c, a); }
static inline u64 rd64(CPUState* c, u32 a) { return mem_read64(c, a); }
static inline void write_u8(CPUState* c, u32 a, u32 v) { mem_write8(c, a, (u8)v); }
static inline void write_u16(CPUState* c, u32 a, u32 v) { mem_write16(c, a, (u16)v); }
static inline void write_u32(CPUState* c, u32 a, u32 v) { mem_write32(c, a, v); }
static inline void wr64(CPUState* c, u32 a, u64 v) { mem_write64(c, a, v); }

/* doubles as raw bits (stfd / lfd move bits; never let the host touch a NaN) */
static inline u64 f64_bits(f64 d) { union { f64 d; u64 u; } x; x.d = d; return x.u; }
static inline f64 bits_f64(u64 u) { union { f64 d; u64 u; } x; x.u = u; return x.d; }

/* PowerPC shifts: the amount is the low 6 bits of the register, 32..63 shift everything out */
static inline u32 ppc_slw(u32 x, u32 n) { return (n & 0x20) ? 0 : x << (n & 31); }
static inline u32 ppc_srw(u32 x, u32 n) { return (n & 0x20) ? 0 : x >> (n & 31); }

static const u32 K_CARDGetStatusEx      = SDK___CARDGetStatusEx;  /* __CARDGetStatusEx(chan, fileNo, CARDDir*) */
static const u32 K_CARDSetStatusExAsync = SDK___CARDSetStatusExAsync;  /* __CARDSetStatusExAsync(chan, fileNo, CARDDir*, callback) */
static const u32 K_CARDSync             = SDK___CARDSync;  /* __CARDSync(chan) */
static const u32 K_CARDSyncCallback     = SDK___CARDSyncCallback;
static const u32 K_Num2DecInternal      = 0x80342234u;  /* __num2dec_internal(decimal*, double) */
static const u32 K_Frexp                = 0x8034C418u;  /* frexp(double, int*) */
static const u32 K_CountTrailingZero    = 0x80343338u;  /* __count_trailing_zerox(u32) */
static const u32 K_TwoExp               = SDK___num2dec;  /* __two_exp(decimal*, long) (game_symbols: "__num2dec", a misname) */
static const u32 K_Ldexp                = 0x8034C4A4u;  /* ldexp(double, int) */
static const u32 K_Modf                 = 0x8034C668u;  /* modf(double, double*) */
static const u32 K_CvtDblUsll           = 0x80340D98u;  /* __cvt_dbl_usll(double) -> u64 in r3:r4 */
static const u32 K_Ull2Dec              = 0x80343228u;  /* __ull2dec(decimal*, u64 in r5:r6) */
static const u32 K_TimesDec             = 0x80342F9Cu;  /* __timesdec(decimal* result, const decimal*, const decimal*) */
static const u32 K_SFormatter           = 0x80346674u;  /* __sformatter(read_proc, read_arg, format, va_list*) */
static const u32 K_StringRead           = 0x803465E4u;  /* __StringRead - sscanf's read procedure */

/* ======================================================================================================
 * Memory card
 * ====================================================================================================== */

enum { CARDDIR_PERMISSION = 0x34 };   /* CARDDir: the file's attribute byte (public / no-copy / no-move) */
/* port_CARDSetAttributes stack slots (frame 0x68) */
enum { CSA_FRAME = 0x68, CSA_DIRENT = 0x14, CSA_SAVE_R29 = 0x5C, CSA_SAVE_R30 = 0x60, CSA_SAVE_R31 = 0x64 };

/** CARDSetAttributes(chan, fileNo, attr) -> CARD result: reads the file's directory entry, sets its permission byte
 * to attr and writes the entry back (asynchronously with __CARDSyncCallback, then waits with __CARDSync). A negative
 * result of either step is returned at once. Original 0x80331654 (33 instr), frame 0x68 (r29..r31 saved); the
 * CARDDir copy lives at sp+0x14. */
void port_CARDSetAttributes(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 chan = ctx->gpr[3], file_no = ctx->gpr[4], attr = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, CSA_FRAME);
    write_u32(ctx, sp + CSA_SAVE_R31, s31);
    write_u32(ctx, sp + CSA_SAVE_R30, s30);
    write_u32(ctx, sp + CSA_SAVE_R29, s29);
    ctx->gpr[31] = attr; ctx->gpr[30] = file_no; ctx->gpr[29] = chan;
    const u32 dirent = sp + CSA_DIRENT;               /* local CARDDir copy */
    u32 result = guest_call(ctx, K_CARDGetStatusEx, chan, file_no, dirent);
    ctx->lr = 0x80331680u;
    if ((s32)result >= 0) {
        write_u8(ctx, dirent + CARDDIR_PERMISSION, attr);
        result = guest_call(ctx, K_CARDSetStatusExAsync, chan, file_no, dirent, K_CARDSyncCallback);
        ctx->lr = 0x803316A8u;
        if ((s32)result >= 0) {
            result = guest_call(ctx, K_CARDSync, chan);
            ctx->lr = 0x803316BCu;
        }
    }
    ctx->gpr[3] = result;
    ctx->gpr[29] = s29; ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, CSA_FRAME);
}

/* ======================================================================================================
 * C++ runtime
 * ====================================================================================================== */

static const u32 G_GlobalDestructorChain = SMALL_DATA_BELOW(0x3638);   /* 0x8057E8E8: head of the static destructor chain */

/** __register_global_object(object, destructor, chain_record): pushes the 12-byte record {next, destructor, object}
 * onto the global destructor chain (run at exit). r3 is left as the object. Original 0x80340294 (6 instr), leaf. */
void port_register_global_object(CPUState* ctx)
{
    const u32 object = ctx->gpr[3], dtor = ctx->gpr[4], rec = ctx->gpr[5];
    write_u32(ctx, rec + 0, read_u32(ctx, G_GlobalDestructorChain));
    write_u32(ctx, rec + 4, dtor);
    write_u32(ctx, rec + 8, object);
    write_u32(ctx, G_GlobalDestructorChain, rec);
}

/* ======================================================================================================
 * MSL ansi_fp: double -> decimal digits
 * ====================================================================================================== */

/* decimal record: sign (s8 +0), exp (s16 +2), sig.length (u8 +4), sig.text[] (+5, one digit 0..9 per byte, or the
 * characters '0'.. after __num2dec, or 'N' / 'I' for NaN / infinity) */
enum { DEC_SIGN = 0, DEC_EXP = 2, DEC_LEN = 4, DEC_TEXT = 5 };
/* port_MSL_num2dec stack slots (frame 0x10) */
enum { N2DS_FRAME = 0x10, N2DS_SAVE_R30 = 0x08, N2DS_SAVE_R31 = 0x0C };
/* decform record: style (s8 +0), digits (s16 +2) */
enum { DECFORM_DIGITS = 2 };
/* port_MSL_num2dec_internal stack slots (frame 0xB0) */
enum {
    N2D_FRAME = 0xB0,
    N2D_X = 0x08,           /* x, then |x| (the argument of frexp's f1) */
    N2D_EXP = 0x10,         /* frexp's exponent out-parameter */
    N2D_FRAC = 0x18,        /* frac as a double (the low word is at +4) */
    N2D_X_COPY_NAN = 0x20,  /* copy of x on the NaN / infinity path */
    N2D_X_COPY = 0x28,      /* copy of x made by the inline fpclassify */
    N2D_INT_PART = 0x30,    /* modf's integer-part out-parameter */
    N2D_POW2_DEC = 0x38,    /* decimal record: 2^(exp - num_bits) */
    N2D_INT_DEC = 0x64,     /* decimal record: the integer of frac's significant bits */
    N2D_SAVE_R29 = 0x9C, N2D_SAVE_R30 = 0xA0, N2D_SAVE_R31 = 0xA4, N2D_SAVE_F31 = 0xA8
};

/* the inline fpclassify of the original on the two words of a double: 1 NaN, 2 infinite, 3 zero, 4 normal,
 * 5 subnormal */
static u32 msl_fpclassify(u32 hi, u32 lo)
{
    const u32 exp = hi & 0x7FF00000u;
    const int mant = (hi & 0x000FFFFFu) != 0 || lo != 0;
    if (exp == 0x7FF00000u) return mant ? 1u : 2u;
    if (exp == 0) return mant ? 5u : 3u;
    return 4u;
}

/** __num2dec_internal(d, x): the exact decimal expansion of the double x into d. Zero gives one digit 0 (exp 0);
 * NaN / infinity give the single character 'N' / 'I'; otherwise |x| = frac * 2^exp (frexp), the significant bits of
 * frac become an integer (ldexp + modf + __cvt_dbl_usll -> __ull2dec) which is multiplied by the decimal power of two
 * (__two_exp) with __timesdec. The sign byte is set last. r3 = __timesdec's result on that path, 0 for zero, and
 * 0x7FF00000 for NaN / infinity (the masked exponent the classify left in r3); f1 = what the callees leave (x itself on
 * the early paths). Original 0x80342234 (143 instr), frame 0xB0 (r29..r31, f31 saved). */
void port_MSL_num2dec_internal(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u64 f31_saved = f64_bits(ctx->fpr[31]);
    const u32 d = ctx->gpr[3];
    const f64 x = ctx->fpr[1];
    const u64 xb = f64_bits(x);
    const u32 sp = port_frame_enter(ctx, N2D_FRAME);
    wr64(ctx, sp + N2D_SAVE_F31, f31_saved);
    write_u32(ctx, sp + N2D_SAVE_R31, s31);
    write_u32(ctx, sp + N2D_SAVE_R30, s30);
    wr64(ctx, sp + N2D_X, xb);
    write_u32(ctx, sp + N2D_SAVE_R29, s29);
    const u32 sign = (u32)(xb >> 63);                 /* signbit(x): 0 or 1 */
    ctx->gpr[31] = sign; ctx->gpr[30] = d;
    u32 r3;

    if (x == 0.0) {                                   /* +0 / -0 */
        write_u8(ctx, d + DEC_SIGN, sign);
        write_u16(ctx, d + DEC_EXP, 0);
        write_u8(ctx, d + DEC_LEN, 1);
        write_u8(ctx, d + DEC_TEXT, 0);
        r3 = 0;
    } else {
        wr64(ctx, sp + N2D_X_COPY, xb);
        const u32 hi = (u32)(xb >> 32), lo = (u32)xb;
        if (msl_fpclassify(hi, lo) <= 2) {            /* NaN or infinity: one character */
            write_u8(ctx, d + DEC_SIGN, sign);
            wr64(ctx, sp + N2D_X_COPY_NAN, xb);
            write_u16(ctx, d + DEC_EXP, 0);
            write_u8(ctx, d + DEC_LEN, 1);
            write_u8(ctx, d + DEC_TEXT, msl_fpclassify(hi, lo) == 1 ? 'N' : 'I');
            r3 = hi & 0x7FF00000u;
        } else {
            if (sign) wr64(ctx, sp + N2D_X, xb ^ 0x8000000000000000ull);    /* x = -x */
            ctx->fpr[1] = bits_f64(rd64(ctx, sp + N2D_X));
            const u32 exp_at = sp + N2D_EXP;
            guest_call(ctx, K_Frexp, exp_at);                                /* frac = frexp(|x|, &exp) */
            ctx->lr = 0x803423C8u;
            const u64 frac = f64_bits(ctx->fpr[1]);
            ctx->fpr[31] = ctx->fpr[1];
            wr64(ctx, sp + N2D_FRAC, frac);
            /* trailing zero bits of frac's 53-bit significand (implicit bit forced on) */
            u32 tz;
            const u32 frac_lo = read_u32(ctx, sp + N2D_FRAC + 4);
            if (frac_lo != 0) {
                tz = guest_call(ctx, K_CountTrailingZero, frac_lo);
                ctx->lr = 0x803423E0u;
            } else {
                tz = guest_call(ctx, K_CountTrailingZero, read_u32(ctx, sp + N2D_FRAC) | 0x00100000u);
                ctx->lr = 0x803423F0u;
                tz += 0x20;
            }
            const u32 num_bits = (u32)(s32)(s16)(0x35 - tz);                 /* significant bits to extract */
            ctx->gpr[29] = num_bits;
            const u32 pow2_exp = (u32)(s32)(s16)(read_u32(ctx, exp_at) - num_bits);
            guest_call(ctx, K_TwoExp, sp + N2D_POW2_DEC, pow2_exp);                  /* pow2_d = 2^(exp - num_bits) */
            ctx->lr = 0x80342410u;
            ctx->fpr[1] = ctx->fpr[31];
            guest_call(ctx, K_Ldexp, num_bits);                              /* frac * 2^num_bits */
            ctx->lr = 0x8034241Cu;
            guest_call(ctx, K_Modf, sp + N2D_INT_PART);                              /* integer part -> N2D_INT_PART */
            ctx->lr = 0x80342424u;
            ctx->fpr[1] = bits_f64(rd64(ctx, sp + N2D_INT_PART));
            const u32 ull_hi = guest_call(ctx, K_CvtDblUsll, ctx->gpr[3]);  /* (u64) integer part */
            ctx->lr = 0x8034242Cu;
            const u32 ull_lo = ctx->gpr[4];
            guest_call(ctx, K_Ull2Dec, sp + N2D_INT_DEC, ull_lo, ull_hi, ull_lo);   /* int_d */
            ctx->lr = 0x8034243Cu;
            r3 = guest_call(ctx, K_TimesDec, d, sp + N2D_INT_DEC, sp + N2D_POW2_DEC);       /* d = int_d * pow2_d */
            ctx->lr = 0x8034244Cu;
            write_u8(ctx, d + DEC_SIGN, sign);
        }
    }

    ctx->gpr[3] = r3;
    ctx->fpr[31] = bits_f64(f31_saved);
    ctx->gpr[29] = s29; ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, N2D_FRAME);
}

/** __num2dec(form, x, d): x (f1) as decimal digits for printf's %e/%f/%g. __num2dec_internal gives the exact
 * expansion; unless it is NaN / infinity (first text byte > 9), the digits are cut to form->digits (at most 36),
 * rounding half to even (a 5 followed only by zeros rounds toward the even last digit), a carry out of the first
 * digit becomes "1" with exp + 1; short expansions are padded with zero digits up to that count; exp is made the
 * exponent of the first digit (exp -= length - 1) and the digits become the characters '0'..'9'.
 * r3: the internal's result on the NaN/infinity path, else the last digit value read by the conversion loop (before
 * + '0'), or length - 1 when there are no digits. ctr: after the "rest all zero" scan, end - where it stopped.
 * Original 0x80342090 (105 instr), frame 0x10 (r30, r31 saved). */
void port_MSL_num2dec(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 form = ctx->gpr[3], d = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, N2DS_FRAME);
    write_u32(ctx, sp + N2DS_SAVE_R31, s31);
    write_u32(ctx, sp + N2DS_SAVE_R30, s30);
    s32 digits = (s16)read_u16(ctx, form + DECFORM_DIGITS);
    ctx->gpr[31] = d; ctx->gpr[30] = (u32)digits;
    u32 r3 = guest_call(ctx, K_Num2DecInternal, d, d);       /* x stays in f1; r4 still holds d */
    ctx->lr = 0x803420B4u;

    if (read_u8(ctx, d + DEC_TEXT) <= 9) {                       /* a number, not 'N' / 'I' */
        if (digits > 36) digits = 36;
        const s32 n = digits;
        if (n > 0 && n < (s32)read_u8(ctx, d + DEC_LEN)) {
            /* round to n digits: > 5 up, < 5 down, exactly 5: up if any later digit is non-zero, else to even */
            const u32 first_cut = read_u8(ctx, d + DEC_TEXT + n);
            s32 dir;
            if (first_cut > 5) dir = 1;
            else if (first_cut < 5) dir = -1;
            else {
                u32 p = d + DEC_TEXT + 1 + n;
                const u32 end = d + DEC_TEXT + read_u8(ctx, d + DEC_LEN);
                u32 ctr = end - p;
                dir = 0;
                if (p < end) {
                    for (;;) {
                        if (read_u8(ctx, p) != 0) { dir = 1; break; }
                        p++;
                        if (--ctr == 0) break;
                    }
                }
                ctx->ctr = ctr;
                if (dir == 0) dir = (read_u8(ctx, d + DEC_TEXT + n - 1) & 1) ? 1 : -1;
            }
            write_u8(ctx, d + DEC_LEN, (u32)n);
            if (dir >= 0) {                                  /* add one to the last kept digit, carrying */
                const u32 first = d + DEC_TEXT;
                u32 q = first + (u32)(n - 1);
                for (;;) {
                    const u32 c = read_u8(ctx, q);
                    if (c < 9) { write_u8(ctx, q, c + 1); break; }
                    if (q == first) {
                        write_u8(ctx, q, 1);
                        write_u16(ctx, d + DEC_EXP, (u32)((s32)(s16)read_u16(ctx, d + DEC_EXP) + 1));
                        break;
                    }
                    write_u8(ctx, q, 0);
                    q--;
                }
            }
        }
        /* pad with zero digits up to n */
        u32 len;
        while ((s32)(len = read_u8(ctx, d + DEC_LEN)) < n) {
            write_u8(ctx, d + DEC_LEN, len + 1);
            write_u8(ctx, d + DEC_TEXT + len, 0);
        }
        /* exp of the first digit, then digits -> characters */
        write_u16(ctx, d + DEC_EXP, (u32)((s32)(s16)read_u16(ctx, d + DEC_EXP) - (s32)(len - 1)));
        r3 = len - 1;
        for (u32 i = 0; (s32)i < (s32)read_u8(ctx, d + DEC_LEN); i++) {
            r3 = read_u8(ctx, d + DEC_TEXT + i);
            write_u8(ctx, d + DEC_TEXT + i, r3 + 0x30);
        }
    }

    ctx->gpr[3] = r3;
    ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, N2DS_FRAME);
}

/* ======================================================================================================
 * abs
 * ====================================================================================================== */

/** abs(n) -> |n| (abs(INT_MIN) stays INT_MIN). Original 0x803433A8 (4 instr), leaf. */
void port_abs(CPUState* ctx)
{
    const u32 n = ctx->gpr[3];
    const u32 m = (u32)((s32)n >> 31);                       /* 0 or all ones */
    ctx->gpr[4] = m;
    ctx->gpr[3] = (n ^ m) - m;
}

/* ======================================================================================================
 * memcpy's copy helpers (count >= 0x20 when memcpy calls them; the word loops run at least once). Arguments
 * r3 = destination, r4 = source, r5 = count. Same logic as the static helpers of sys/..._msl1_runtime.c.
 * ====================================================================================================== */

/** __copy_longs_rev_unaligned(dst, src, n): backward copy (descending) when the alignments differ. Head bytes down to
 * the destination end's word boundary, then aligned source words from the top, each destination word built from two
 * neighbouring source words, two per round; an extra word when bit 2 of the count is set; then the 0..3 tail bytes.
 * r3 = the last source word loaded shifted left by 8 * (phase). Original 0x803441E0 (44 instr), leaf. */
void port_copy_longs_rev_unaligned(CPUState* ctx)
{
    u32 n = ctx->gpr[5];
    u32 de = ctx->gpr[3] + n, se = ctx->gpr[4] + n;
    u32 head = de & 3;
    if (head) {
        n -= head;
        do { de--; se--; write_u8(ctx, de, read_u8(ctx, se)); } while (--head);
    }
    const u32 left = (se << 3) & 0x18;
    const u32 phase = se & 3;
    const u32 right = 32 - left;
    u32 rounds = n >> 3;
    u32 b = se - phase;                           /* aligned word holding the byte below se */
    u32 cur = read_u32(ctx, b);
    u32 r3 = 0;                                   /* always set: the round loop runs at least once */
    do {
        const u32 t = read_u32(ctx, b - 4);
        write_u32(ctx, de - 4, ppc_slw(t, left) | ppc_srw(cur, right));
        cur = read_u32(ctx, b - 8);
        r3 = ppc_slw(cur, left);
        write_u32(ctx, de - 8, r3 | ppc_srw(t, right));
        b -= 8; de -= 8;
    } while (--rounds);
    if (n & 4) {
        b -= 4;
        const u32 w = read_u32(ctx, b);
        r3 = ppc_slw(w, left);
        write_u32(ctx, de - 4, r3 | ppc_srw(cur, right));
        de -= 4;
    }
    u32 p = b + phase;
    for (u32 tail = n & 3; tail; tail--) { de--; p--; write_u8(ctx, de, read_u8(ctx, p)); }
    ctx->gpr[3] = r3;
}

/** __copy_longs_unaligned(dst, src, n): forward copy when the alignments differ. Head bytes to the destination word
 * boundary, then aligned source words, each destination word built from two neighbours, two per round; one more word
 * when bit 2 of the count is set; then the 0..3 tail bytes. r3 = address of the last destination byte (dst end - 1).
 * Original 0x80344290 (49 instr), leaf. */
void port_copy_longs_unaligned(CPUState* ctx)
{
    u32 dst = ctx->gpr[3], src = ctx->gpr[4], n = ctx->gpr[5];
    u32 head = (0u - dst) & 3;
    if (head) {
        n -= head;
        do { write_u8(ctx, dst, read_u8(ctx, src)); dst++; src++; } while (--head);
    }
    const u32 phase = src & 3;                    /* byte offset of the source inside its word */
    const u32 left = (src << 3) & 0x18;           /* 8 * phase */
    const u32 right = 32 - left;
    u32 a = src - phase;                          /* address of the last source word loaded */
    u32 cur = read_u32(ctx, a);
    u32 rounds = n >> 3;
    do {
        const u32 next = read_u32(ctx, a + 4);
        write_u32(ctx, dst, ppc_slw(cur, left) | ppc_srw(next, right));
        cur = read_u32(ctx, a + 8);
        write_u32(ctx, dst + 4, ppc_slw(next, left) | ppc_srw(cur, right));
        a += 8; dst += 8;
    } while (--rounds);
    if (n & 4) {
        a += 4;
        const u32 w = read_u32(ctx, a);
        write_u32(ctx, dst, ppc_slw(cur, left) | ppc_srw(w, right));
        dst += 4;
    }
    u32 p = a + phase;                            /* next source byte */
    for (u32 tail = n & 3; tail; tail--) { write_u8(ctx, dst, read_u8(ctx, p)); dst++; p++; }
    ctx->gpr[3] = dst - 1;
}

/** __copy_longs_rev_aligned(dst, src, n): backward copy (descending), same alignment. Head bytes down to the
 * destination end's word boundary, blocks of 8 words, up to 7 words, 0..3 tail bytes. r3 = 0 (the spent loop
 * counters). Original 0x80344354 (43 instr), leaf. */
void port_copy_longs_rev_aligned(CPUState* ctx)
{
    u32 n = ctx->gpr[5];
    u32 de = ctx->gpr[3] + n, se = ctx->gpr[4] + n;
    u32 head = de & 3;
    if (head) {
        n -= head;
        do { de--; se--; write_u8(ctx, de, read_u8(ctx, se)); } while (--head);
    }
    u32 blocks = n >> 5;
    if (blocks) {
        do {
            for (u32 k = 1; k <= 8; k++) write_u32(ctx, de - 4 * k, read_u32(ctx, se - 4 * k));
            de -= 0x20; se -= 0x20;
        } while (--blocks);
    }
    u32 words = (n >> 2) & 7;
    if (words) {
        do { de -= 4; se -= 4; write_u32(ctx, de, read_u32(ctx, se)); } while (--words);
    }
    for (u32 tail = n & 3; tail; tail--) { de--; se--; write_u8(ctx, de, read_u8(ctx, se)); }
    ctx->gpr[3] = 0;
}

/** __copy_longs_aligned(dst, src, n): forward copy, same alignment. Head bytes up to the destination word boundary,
 * blocks of 8 words, up to 7 words, 0..3 tail bytes. r3 = address of the last destination byte (dst end - 1).
 * Original 0x80344400 (48 instr), leaf. */
void port_copy_longs_aligned(CPUState* ctx)
{
    u32 dst = ctx->gpr[3], src = ctx->gpr[4], n = ctx->gpr[5];
    u32 head = (0u - dst) & 3;
    if (head) {
        n -= head;
        do { write_u8(ctx, dst, read_u8(ctx, src)); dst++; src++; } while (--head);
    }
    u32 blocks = n >> 5;
    if (blocks) {
        do {
            for (u32 k = 0; k < 8; k++) write_u32(ctx, dst + 4 * k, read_u32(ctx, src + 4 * k));
            dst += 0x20; src += 0x20;
        } while (--blocks);
    }
    u32 words = (n >> 2) & 7;
    if (words) {
        do { write_u32(ctx, dst, read_u32(ctx, src)); dst += 4; src += 4; } while (--words);
    }
    for (u32 tail = n & 3; tail; tail--) { write_u8(ctx, dst, read_u8(ctx, src)); dst++; src++; }
    ctx->gpr[3] = dst - 1;
}

/* ======================================================================================================
 * sscanf
 * ====================================================================================================== */

/* sscanf's frame (0x90) */
enum {
    SS_SAVE_GPR = 0x08,     /* r3..r10 (va_list register save area) */
    SS_SAVE_FPR = 0x28,     /* f1..f8, only when the caller set cr1.eq (float arguments in registers) */
    SS_ISC      = 0x68,     /* __InStrCtrl {next char pointer, eof flag} */
    SS_VA_LIST  = 0x70,     /* va_list {gpr count, fpr count, overflow area, save area} */
    SS_FRAME    = 0x90,
    SS_SAVE_R31 = 0x8C,
    SS_OVERFLOW = 0x98      /* the caller's parameter area: the 9th+ arguments */
};
enum { ISC_PTR = 0, ISC_EOF = 4 };

/** sscanf(str, format, ...) -> number of fields assigned (__sformatter's result), or -1 when str is NULL or empty.
 * Spills the variable arguments (va_start with the two named ones used), and scans with __sformatter reading through
 * __StringRead from an {str, eof = 0} record. Original 0x80346520 (49 instr), frame 0x90 (r31 saved = the va_list). */
void port_sscanf(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s31 = ctx->gpr[31];
    const u32 str = ctx->gpr[3], fmt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, SS_FRAME);
    write_u32(ctx, sp + SS_SAVE_R31, s31);
    if (ctx->cr & (1u << 25)) {                   /* cr1.eq (bit 6) */
        for (u32 k = 0; k < 8; k++) wr64(ctx, sp + SS_SAVE_FPR + 8 * k, f64_bits(ctx->fpr[1 + k]));
    }
    for (u32 k = 0; k < 8; k++) write_u32(ctx, sp + SS_SAVE_GPR + 4 * k, ctx->gpr[3 + k]);
    const u32 va = sp + SS_VA_LIST;
    ctx->gpr[31] = va;
    write_u32(ctx, va + 0, 0x02000000u);               /* gpr count 2 (str, fmt), fpr count 0 */
    write_u32(ctx, va + 4, sp + SS_OVERFLOW);
    write_u32(ctx, va + 8, sp + SS_SAVE_GPR);
    write_u32(ctx, sp + SS_ISC + ISC_PTR, str);
    u32 r3;
    if (str == 0 || read_u8(ctx, str) == 0) {
        r3 = 0xFFFFFFFFu;
    } else {
        write_u32(ctx, sp + SS_ISC + ISC_EOF, 0);
        r3 = guest_call(ctx, K_SFormatter, K_StringRead, sp + SS_ISC, fmt, va);
        ctx->lr = 0x803465D0u;
    }
    ctx->gpr[3] = r3;
    ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, SS_FRAME);
}

/** __StringRead(isc, ch, action) -> sscanf's character source over a string record {next, eof}.
 *   action 0 (get):   the next byte (zero-extended) and advance; at the NUL set eof = 1 and answer -1 (no advance)
 *   action 1 (unget): if eof is clear step back one byte, else clear eof; answers ch
 *   action 2 (test eof): answers the eof flag
 *   any other action: 0
 * Original 0x803465E4 (36 instr), leaf. */
void port_StringRead(CPUState* ctx)
{
    const u32 isc = ctx->gpr[3], ch = ctx->gpr[4];
    const s32 action = (s32)ctx->gpr[5];
    ctx->gpr[6] = isc;
    u32 r3;
    switch (action) {
    case 0: {
        const u32 p = read_u32(ctx, isc + ISC_PTR);
        const u32 c = read_u8(ctx, p);
        ctx->gpr[4] = p;
        if (c == 0) {
            write_u32(ctx, isc + ISC_EOF, 1);
            r3 = 0xFFFFFFFFu;
        } else {
            write_u32(ctx, isc + ISC_PTR, p + 1);
            r3 = c;
        }
        break;
    }
    case 1:
        if (read_u32(ctx, isc + ISC_EOF) == 0) write_u32(ctx, isc + ISC_PTR, read_u32(ctx, isc + ISC_PTR) - 1);
        else write_u32(ctx, isc + ISC_EOF, 0);
        r3 = ch;
        break;
    case 2:
        r3 = read_u32(ctx, isc + ISC_EOF);
        break;
    default:
        r3 = 0;
        break;
    }
    ctx->gpr[3] = r3;
}
