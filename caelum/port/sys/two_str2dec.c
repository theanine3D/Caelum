/* l8b - MSL ansi_fp decimal-conversion helpers (vendor code, 2026-11-23): the big-integer decimal arithmetic behind
 * __num2dec / __num2dec_internal (ported in sys/..._l6c_sdk.c), as readable C working on guest memory.
 *
 *   0x80342B70 __two_exp (game_symbols: "__num2dec", a misname)   0x80342EB0 __str2dec
 *   0x80342F9C __timesdec                                          0x80343228 __ull2dec
 *   0x80343338 __count_trailing_zerox
 *
 * The `decimal` record (MSL): sign (s8 +0), exp (s16 +2: the exponent of the FIRST digit), sig.length (u8 +4),
 * sig.text[36] (+5, one digit value 0..9 per byte). 0x2A bytes in all (the struct copies move 10 words + 1 halfword).
 *
 * Memory goes through the generic accessors (mem_readN / mem_writeN of DolRecomp core/cpu.h), not port.h's g_*
 * (PORT_BRIEF lesson 8 / PORT_BRIEF_SDK rule 1). All arithmetic here is integer; no function touches f1.
 */

#include "port.h"

static inline u32 read_u8(CPUState* c, u32 a) { return mem_read8(c, a); }
static inline u32 read_u16(CPUState* c, u32 a) { return mem_read16(c, a); }
static inline u32 read_u32(CPUState* c, u32 a) { return mem_read32(c, a); }
static inline void write_u8(CPUState* c, u32 a, u32 v) { mem_write8(c, a, (u8)v); }
static inline void write_u16(CPUState* c, u32 a, u32 v) { mem_write16(c, a, (u16)v); }
static inline void write_u32(CPUState* c, u32 a, u32 v) { mem_write32(c, a, v); }

/* PowerPC srw: the amount is the low 6 bits of the register, 32..63 shift everything out */
static inline u32 ppc_srw(u32 x, u32 n) { return (n & 0x20) ? 0 : x >> (n & 31); }

/* decimal record */
enum { DEC_SIGN = 0, DEC_EXP = 2, DEC_LEN = 4, DEC_TEXT = 5, DEC_SIZE = 0x2A };
enum { SIGDIGLEN = 36 };   /* capacity of sig.text */
enum { DEC_WORDS_BYTES = 0x28 };   /* the 10 whole words of a decimal copy; the trailing halfword is at +0x28 */

/* stack slots (offsets from sp) */
enum {
    /* port_two_exp, frame 0xD0 */
    TWOEXP_STK_T        = 0x8C,   /* t = 2^(exp/2), a decimal */
    TWOEXP_STK_COPY     = 0x60,   /* copy of result before the odd-exponent fixup, a decimal */
    TWOEXP_STK_TWO      = 0x34,   /* the decimal "2" */
    TWOEXP_STK_FIVE     = 0x08,   /* the decimal "5" e-1 (0.5) */
    TWOEXP_STK_SAVED_R31 = 0xCC,
    TWOEXP_STK_SAVED_R30 = 0xC8,
    TWOEXP_STK_SAVED_R29 = 0xC4,
    /* port_timesdec, frame 0x60 */
    TIMES_STK_BUF       = 0x08,   /* product digit buffer (72 bytes), filled downwards */
    TIMES_STK_SAVED_R31 = 0x5C,
    TIMES_STK_SAVED_R30 = 0x58,
    TIMES_STK_SAVED_R29 = 0x54,
    /* port_ull2dec, frame 0x20 */
    ULL_STK_SAVED_R31   = 0x1C,
    ULL_STK_SAVED_R30   = 0x18,
    ULL_STK_SAVED_R29   = 0x14,
    ULL_STK_SAVED_R28   = 0x10
};

/* ---- callees ---- */
static const u32 K_TwoExp   = SDK___num2dec;  /* __two_exp(decimal*, long) - recursive */
static const u32 K_Str2Dec  = 0x80342EB0u;  /* __str2dec(decimal*, const char* digits, short exp) */
static const u32 K_TimesDec = 0x80342F9Cu;  /* __timesdec(decimal* result, const decimal* x, const decimal* y) */
static const u32 K_Mod2u    = SDK___mod2u;  /* __mod2u(u64 a in r3:r4, u64 b in r5:r6) -> a % b in r3:r4 */
static const u32 K_Div2u    = 0x80340864u;  /* __div2u(u64 a in r3:r4, u64 b in r5:r6) -> a / b in r3:r4 */

/* __two_exp's string pool (.data 0x8042EA90): the decimal digits of the tabulated powers of two */
static const u32 K_TwoExpStrings = G_TWO_EXP_STRINGS;

/* Round the digit string of d up by one unit in its last place, carrying: a 9 becomes 0 and the carry moves left;
 * a carry out of the first digit leaves "1" there (the rest already 0) and adds one to exp. Shared tail of
 * __str2dec and __timesdec (identical code in both). */
static void dec_round_up(CPUState* ctx, u32 d)
{
    const u32 first = d + DEC_TEXT;
    u32 p = first + (read_u8(ctx, d + DEC_LEN) - 1u);
    for (;;) {
        const u32 c = read_u8(ctx, p);
        if (c < 9) { write_u8(ctx, p, c + 1); return; }
        if (p == first) {
            write_u8(ctx, p, 1);
            write_u16(ctx, d + DEC_EXP, (u32)((s32)(s16)read_u16(ctx, d + DEC_EXP) + 1));
            return;
        }
        write_u8(ctx, p, 0);
        p--;
    }
}

/* ======================================================================================================
 * __two_exp
 * ====================================================================================================== */

/* the tabulated cases of the switch: exponent -> digits (offset in the string pool) and decimal exponent, plus the
 * address of the case's code (the switch's bctr leaves it in ctr) */
typedef struct { s16 exp2; u16 str_off; s16 exp10; u32 case_addr; } TwoExpCase;
static const TwoExpCase k_two_exp_cases[] = {
    { -64, 0x25, -20, 0x80342BB8u },   /* 542101086242752217003726400434970855712890625 e-20 */
    { -53, 0x53, -16, 0x80342BD0u },   /* 11102230246251565404236316680908203125 e-16 */
    { -32, 0x7A, -10, 0x80342BE8u },   /* 23283064365386962890625 e-10 */
    { -16, 0x92,  -5, 0x80342C00u },   /* 152587890625 e-5 */
    {  -8, 0x9F,  -3, 0x80342C18u },   /* 390625 */
    {  -7, 0xA6,  -3, 0x80342C30u },   /* 78125 */
    {  -6, 0xAC,  -2, 0x80342C48u },   /* 15625 */
    {  -5, 0xB2,  -2, 0x80342C60u },   /* 3125 */
    {  -4, 0xB7,  -2, 0x80342C78u },   /* 625 */
    {  -3, 0xBB,  -1, 0x80342C90u },   /* 125 */
    {  -2, 0xBF,  -1, 0x80342CA8u },   /* 25 */
    {  -1, 0xC2,  -1, 0x80342CC0u },   /* 5 */
    {   0, 0xC4,   0, 0x80342CD8u },   /* 1 */
    {   1, 0xC6,   0, 0x80342CF0u },   /* 2 */
    {   2, 0xC8,   0, 0x80342D08u },   /* 4 */
    {   3, 0xCA,   0, 0x80342D20u },   /* 8 */
    {   4, 0xCC,   1, 0x80342D38u },   /* 16 */
    {   5, 0xCF,   1, 0x80342D50u },   /* 32 */
    {   6, 0xD2,   1, 0x80342D68u },   /* 64 */
    {   7, 0xD5,   2, 0x80342D80u },   /* 128 */
    {   8, 0xD9,   2, 0x80342D98u },   /* 256 */
};
enum { STR_TWO = 0xC6, STR_FIVE = 0xC2 };     /* "2" (2e0) and "5" (5e-1) */
static const u32 K_TwoExpGeneral = 0x80342DB0u;  /* the switch's default code (jump-table entries for -63..8 gaps) */

/** __two_exp(result, exp): result = 2^exp exactly, as a decimal. exp is used as a short. Tabulated powers (-64, -53,
 * -32, -16, -8..8) come straight from their digit strings via __str2dec; any other exponent recurses:
 * t = 2^(exp/2) (truncating), result = t * t, and for an odd exp result = result * 2 (exp > 0) or result * 0.5
 * (exp < 0) through a copy of result. r3 = the last callee's r3 (result). ctr: the jump target when the switch
 * jumped (exp in -64..8), else what the callees leave. Original 0x80342B70 (208 instr), frame 0xD0 (r29..r31 saved):
 * t at sp+0x8C, the copy of result at sp+0x60, the "2" at sp+0x34, the "5" at sp+0x08. */
void port_two_exp(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 result = ctx->gpr[3], exp_arg = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0xD0);
    /* prologue: save r29..r31 into the frame */
    write_u32(ctx, sp + TWOEXP_STK_SAVED_R31, s31);
    write_u32(ctx, sp + TWOEXP_STK_SAVED_R30, s30);
    write_u32(ctx, sp + TWOEXP_STK_SAVED_R29, s29);
    /* r31 = result, r29 = raw exp, r30 = exp as a signed short */
    const s32 e = (s16)exp_arg;
    ctx->gpr[31] = result; ctx->gpr[29] = exp_arg; ctx->gpr[30] = (u32)e;
    u32 r3;

    /* the switch: a jump table over e + 64 in 0..72 (unsigned compare), gaps going to the general code */
    const TwoExpCase* hit = 0;
    if ((u32)(e + 64) <= 72u) {
        ctx->ctr = K_TwoExpGeneral;
        for (u32 i = 0; i < sizeof k_two_exp_cases / sizeof k_two_exp_cases[0]; i++)
            if (k_two_exp_cases[i].exp2 == e) { hit = &k_two_exp_cases[i]; break; }
        if (hit) ctx->ctr = hit->case_addr;
    }

    if (hit) {
        /* tabulated power: build it from its digit string */
        r3 = guest_call(ctx, K_Str2Dec, result, K_TwoExpStrings + hit->str_off, (u32)(s32)hit->exp10);
        ctx->lr = hit->case_addr + 0x14;
    } else {
        const s32 half = (s16)(e / 2);                             /* (e + (e >>> 31)) >> 1, truncating */
        const u32 t = sp + TWOEXP_STK_T;
        guest_call(ctx, K_TwoExp, t, (u32)half);                   /* t = 2^(e/2) */
        ctx->lr = SDK___num2dec + 0x258;
        r3 = guest_call(ctx, K_TimesDec, result, t, t);            /* result = t * t */
        ctx->lr = SDK___num2dec + 0x268;
        if (e & 1) {
            const u32 copy = sp + TWOEXP_STK_COPY;                            /* copy = *result (10 words + 1 halfword) */
            for (u32 o = 0; o < DEC_WORDS_BYTES; o += 8) {
                const u32 a = read_u32(ctx, result + o), b = read_u32(ctx, result + o + 4);
                write_u32(ctx, copy + o, a);
                write_u32(ctx, copy + o + 4, b);
            }
            write_u16(ctx, copy + DEC_WORDS_BYTES, read_u16(ctx, result + DEC_WORDS_BYTES));
            if (e > 0) {                                           /* result = copy * 2 */
                const u32 two = sp + TWOEXP_STK_TWO;
                guest_call(ctx, K_Str2Dec, two, K_TwoExpStrings + STR_TWO, 0);
                ctx->lr = SDK___num2dec + 0x2E8;
                r3 = guest_call(ctx, K_TimesDec, result, copy, two);
                ctx->lr = SDK___num2dec + 0x2F8;
            } else {                                               /* result = copy * 0.5 */
                const u32 five = sp + TWOEXP_STK_FIVE;
                guest_call(ctx, K_Str2Dec, five, K_TwoExpStrings + STR_FIVE, (u32)-1);
                ctx->lr = SDK___num2dec + 0x314;
                r3 = guest_call(ctx, K_TimesDec, result, copy, five);
                ctx->lr = SDK___num2dec + 0x324;
            }
        }
    }

    /* epilogue: restore r29..r31 and lr */
    ctx->gpr[3] = r3;
    ctx->gpr[29] = s29; ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0xD0);
}

/* ======================================================================================================
 * __str2dec
 * ====================================================================================================== */

/** __str2dec(d, s, exp): d = the digit string s ("0".."9" characters) with decimal exponent exp, sign 0. At most 36
 * digits are taken; if more follow, the first dropped character decides the rounding: a (signed) char < 5 truncates
 * (note: compared with the value 5, not '5', so every digit character rounds); otherwise round up if any later
 * character is not '0', else round half to even on the last kept digit. r3 stays d. Original 0x80342EB0 (59 instr),
 * leaf without frame. */
void port_str2dec(CPUState* ctx)
{
    const u32 d = ctx->gpr[3];
    u32 s = ctx->gpr[4];
    write_u16(ctx, d + DEC_EXP, ctx->gpr[5]);
    write_u8(ctx, d + DEC_SIGN, 0);
    u32 i = 0;
    while ((s32)i < SIGDIGLEN && read_u8(ctx, s) != 0) {
        write_u8(ctx, d + DEC_TEXT + i, read_u8(ctx, s) - 0x30);
        s++;
        i++;
    }
    write_u8(ctx, d + DEC_LEN, i);

    const s32 c = (s8)read_u8(ctx, s);
    if (c == 0 || c < 5) return;
    /* exactly-half test: everything after the first dropped character must be '0' */
    for (u32 p = s + 1; read_u8(ctx, p) != 0; p++)
        if (read_u8(ctx, p) != 0x30) { dec_round_up(ctx, d); return; }
    if ((read_u8(ctx, d + DEC_LEN + i) & 1) == 0) return;          /* sig.text[i - 1] even: stays */
    dec_round_up(ctx, d);
}

/* ======================================================================================================
 * __timesdec
 * ====================================================================================================== */

/** __timesdec(result, x, y): result = x * y (schoolbook multiplication of the digit strings, column by column from
 * the least significant end into a 72-byte buffer on the stack, with one running carry accumulator), exp = x.exp +
 * y.exp (+1 if the final carry adds a leading digit), sign 0. The product is cut to 36 digits and rounded like
 * __str2dec (> 5 up; exactly 5: up if any later digit is non-zero, else half to even). r3 stays result. ctr: 0 after
 * any column with terms, end - (where the zero scan stopped) after an exactly-5 cut. Original 0x80342F9C
 * (163 instr), leaf with frame 0x60 (r29..r31 saved, no r1 move written here); the buffer is sp+0x08..sp+0x50. */
void port_timesdec(CPUState* ctx)
{
    const u32 result = ctx->gpr[3], x = ctx->gpr[4], y = ctx->gpr[5];
    const u32 sp = ctx->gpr[1] - 0x60;
    write_u32(ctx, sp, ctx->gpr[1]);                                   /* back chain of the stwu */
    write_u32(ctx, sp + TIMES_STK_SAVED_R31, ctx->gpr[31]);
    write_u32(ctx, sp + TIMES_STK_SAVED_R30, ctx->gpr[30]);
    write_u32(ctx, sp + TIMES_STK_SAVED_R29, ctx->gpr[29]);

    /* number of product columns = x.len + y.len - 1; sign is positive */
    const u32 ylen0 = read_u8(ctx, y + DEC_LEN), xlen0 = read_u8(ctx, x + DEC_LEN);
    s32 i = (s32)(xlen0 + (ylen0 - 1u));                          /* number of product columns */
    write_u8(ctx, result + DEC_SIGN, 0);
    u32 pdigit = sp + TIMES_STK_BUF + (u32)(i + 1);                           /* digits are stored downwards from here */
    const u32 end = pdigit;
    u32 acc = 0;

    for (; i > 0; i--) {
        /* column i: terms x.text[j + t] * y.text[k - t], t = 0..l-1 */
        s32 k = (s32)read_u8(ctx, y + DEC_LEN) - 1;
        s32 j = i - k - 1;
        if (j < 0) { j = 0; k = i - 1; }
        const s32 xl = (s32)read_u8(ctx, x + DEC_LEN) - j;
        s32 l = k + 1;
        if (l > xl) l = xl;
        u32 xp = x + DEC_TEXT + (u32)j, yp = y + DEC_TEXT + (u32)k;
        if (l > 0) {
            for (s32 t = 0; t < l; t++) { acc += read_u8(ctx, xp) * read_u8(ctx, yp); xp++; yp--; }
            ctx->ctr = 0;                                         /* the bdnz loops ran out */
        }
        pdigit--;
        write_u8(ctx, pdigit, acc % 10u);
        acc /= 10u;
    }

    write_u16(ctx, result + DEC_EXP, (u32)((s32)(s16)read_u16(ctx, x + DEC_EXP) + (s32)(s16)read_u16(ctx, y + DEC_EXP)));
    if (acc != 0) {                                               /* leftover carry: one more leading digit */
        pdigit--;
        write_u8(ctx, pdigit, acc);
        write_u16(ctx, result + DEC_EXP, (u32)((s32)(s16)read_u16(ctx, result + DEC_EXP) + 1));
    }

    /* move up to 36 digits into result */
    u32 n = 0;
    while ((s32)n < SIGDIGLEN && pdigit < end) {
        write_u8(ctx, result + DEC_TEXT + n, read_u8(ctx, pdigit));
        n++;
        pdigit++;
    }
    write_u8(ctx, result + DEC_LEN, n);
    if (pdigit >= end) return;                                    /* nothing dropped: exact */

    /* round on the dropped digits */
    const u32 c = read_u8(ctx, pdigit);
    if (c < 5) return;
    if (c == 5) {
        u32 p = pdigit + 1;
        u32 ctr = end - p;
        ctx->ctr = ctr;
        if (p < end) {
            for (;;) {
                if (read_u8(ctx, p) != 0) { dec_round_up(ctx, result); return; }
                p++;
                ctx->ctr = --ctr;
                if (ctr == 0) break;
            }
        }
        if ((read_u8(ctx, pdigit - 1) & 1) == 0) return;               /* last kept digit even: stays */
    }
    dec_round_up(ctx, result);
}

/* ======================================================================================================
 * __ull2dec
 * ====================================================================================================== */

/** __ull2dec(d, value): d = the unsigned 64-bit value (r5 = high word, r6 = low word; r4 is unused) as a decimal,
 * sign 0, exp = number of digits - 1. Zero gives one digit 0 and exp 0. Digits are produced least significant first
 * with __mod2u / __div2u by 10 (one call pair per digit) and then reversed in place. r3 = the digit count (0 for
 * zero). Original 0x80343228 (68 instr), frame 0x20 (r28..r31 saved; r31 = d, r30 = 0, r29:r28 = value while the
 * callees run). */
void port_ull2dec(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    const u32 s28 = ctx->gpr[28], s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 d = ctx->gpr[3];
    u32 hi = ctx->gpr[5], lo = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x20);
    write_u32(ctx, sp + ULL_STK_SAVED_R31, s31);
    write_u32(ctx, sp + ULL_STK_SAVED_R30, s30);
    write_u32(ctx, sp + ULL_STK_SAVED_R29, s29);
    write_u32(ctx, sp + ULL_STK_SAVED_R28, s28);
    ctx->gpr[31] = d; ctx->gpr[30] = 0; ctx->gpr[29] = hi; ctx->gpr[28] = lo;
    u32 r3;

    /* zero is the single digit 0 */
    write_u8(ctx, d + DEC_SIGN, 0);
    if ((hi | lo) == 0) {
        write_u16(ctx, d + DEC_EXP, 0);
        write_u8(ctx, d + DEC_LEN, 1);
        write_u8(ctx, d + DEC_TEXT, 0);
        r3 = lo;                                                  /* the xor test left the low word (0) */
    } else {
        write_u8(ctx, d + DEC_LEN, 0);
        while ((hi | lo) != 0) {
            guest_call(ctx, K_Mod2u, hi, lo, 0, 10);              /* value % 10 */
            ctx->lr = 0x80343298u;
            const u32 digit = ctx->gpr[4];
            const u32 len = read_u8(ctx, d + DEC_LEN);
            write_u8(ctx, d + DEC_LEN, len + 1);
            write_u8(ctx, d + DEC_TEXT + len, digit);
            hi = guest_call(ctx, K_Div2u, hi, lo, 0, 10);         /* value /= 10 */
            ctx->lr = 0x803432C0u;
            lo = ctx->gpr[4];
            ctx->gpr[29] = hi; ctx->gpr[28] = lo;
        }
        /* reverse the digits (least significant first -> most significant first) */
        u32 p = d + DEC_TEXT, q = d + DEC_TEXT + read_u8(ctx, d + DEC_LEN);
        for (q--; p < q; p++, q--) {
            const u32 a = read_u8(ctx, p);
            write_u8(ctx, p, read_u8(ctx, q));
            write_u8(ctx, q, a);
        }
        r3 = read_u8(ctx, d + DEC_LEN);
        write_u16(ctx, d + DEC_EXP, r3 - 1);
    }

    ctx->gpr[3] = r3;
    ctx->gpr[28] = s28; ctx->gpr[29] = s29; ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x20);
}

/* ======================================================================================================
 * __count_trailing_zerox
 * ====================================================================================================== */

/** __count_trailing_zerox(x) -> the number of trailing zero bits of x (32 for 0): a binary search that tests the
 * low 16, 8, 4, 2, 1 bits under a shrinking mask, shifting the zero halves out. Original 0x80343338 (28 instr), leaf;
 * the loop is copied step for step (mask / step / remaining-bits registers). */
void port_count_trailing_zerox(CPUState* ctx)
{
    u32 x = ctx->gpr[3];
    u32 mask = 0xFFFFu;   /* r8: the low bits under test */
    u32 bits = 32;        /* r5: bits not yet shifted out */
    s32 half = 16;        /* r6: next halving of the step */
    u32 step = 16;        /* r7: width of the current mask */
    u32 count = 0;        /* r4 */
    while (bits != 0) {
        if ((x & mask) == 0) {                                   /* the low `step` bits are all zero */
            count += step;
            x = ppc_srw(x, step);
            bits -= step;
        } else if (mask == 1) {
            break;                                               /* bit 0 is set: done */
        }
        if (half > 1) half /= 2;
        if (mask > 1) { mask = ppc_srw(mask, (u32)half); step -= (u32)half; }
    }
    ctx->gpr[3] = count;
}
