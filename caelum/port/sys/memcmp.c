/* msl1.c - the Metrowerks MSL C library and CodeWarrior runtime helpers of the game's DOL, as readable C.
 *
 * Everything here works on guest memory (big-endian) and keeps the exact memory-write order and the
 * exact result of the original instructions, including the odd cases (a copy of overlapping regions,
 * the word-at-a-time strcmp that answers -1/+1 instead of a byte difference, the 64-bit helpers on a
 * zero divisor).  See port.h for the rules of a port.
 *
 * The word / shifting copy helpers behind memcpy (0x803441E0, 0x80344290, 0x80344354, 0x80344400) are
 * ported here as static functions of memcpy; they are not given a hook of their own.
 */

#include "port.h"

/* Guest memory through the generic accessors (DolRecomp core/cpu.h mem_readN / mem_writeN), not port.h's g_* (2026-11-22):
 * memcpy and the string functions are also called on the locked-cache scratchpad (0xE0000000) and uncached (0xC0000000)
 * addresses, which g_ptr's "a | 0x80000000" maps outside guest RAM - the first build crashed the host at once. */
static inline u32 read_u8(CPUState* c, u32 a) { return mem_read8(c, a); }
static inline u32 read_u16(CPUState* c, u32 a) { return mem_read16(c, a); }
static inline u32 read_u32(CPUState* c, u32 a) { return mem_read32(c, a); }
static inline s32 msl_rs8(CPUState* c, u32 a) { return (s8)mem_read8(c, a); }
static inline void write_u8(CPUState* c, u32 a, u32 v) { mem_write8(c, a, (u8)v); }
static inline void write_u16(CPUState* c, u32 a, u32 v) { mem_write16(c, a, (u16)v); }
static inline void write_u32(CPUState* c, u32 a, u32 v) { mem_write32(c, a, v); }
#define g_u8  read_u8
#define g_u16 read_u16
#define g_u32 read_u32
#define g_s8  msl_rs8
#define g_w8  write_u8
#define g_w16 write_u16
#define g_w32 write_u32

/* ---- PowerPC shift semantics (shift amount = low 6 bits of the register; 32..63 shifts everything out) ---- */
static inline u32 ppc_slw(u32 x, u32 n) { return (n & 0x20) ? 0 : x << (n & 31); }
static inline u32 ppc_srw(u32 x, u32 n) { return (n & 0x20) ? 0 : x >> (n & 31); }
static inline u32 ppc_sraw(u32 x, u32 n) {
    if (n & 0x20) return (x & 0x80000000u) ? 0xFFFFFFFFu : 0;
    return (u32)((s32)x >> (n & 31));
}

/* the "has a zero byte" probe of the word loops: (w - 0x01010101) & 0x80808080 (also fires for bytes >= 0x80) */
static inline u32 msl_zero_probe(u32 w) { return (w - 0x01010101u) & 0x80808080u; }

/* ======================================================================================================
 * memcpy and its four copy helpers
 * ====================================================================================================== */

/* 0x80344400 (48 instr): forward copy, source and destination have the same alignment (mod 4), count >= 0x20.
 * Head bytes up to the destination word boundary, then blocks of 8 words (read word, write word, ascending),
 * then up to 7 single words, then the 0..3 tail bytes. */
static void msl_copy_fwd_same(CPUState* ctx, u32 dst, u32 src, u32 n) {
    u32 head = (0u - dst) & 3;
    if (head) {
        n -= head;
        do { g_w8(ctx, dst, g_u8(ctx, src)); dst++; src++; } while (--head);
    }
    u32 blocks = n >> 5;
    if (blocks) {
        do {
            for (u32 k = 0; k < 8; k++) g_w32(ctx, dst + 4 * k, g_u32(ctx, src + 4 * k));
            dst += 0x20; src += 0x20;
        } while (--blocks);
    }
    u32 words = (n >> 2) & 7;
    if (words) {
        do { g_w32(ctx, dst, g_u32(ctx, src)); dst += 4; src += 4; } while (--words);
    }
    for (u32 tail = n & 3; tail; tail--) { g_w8(ctx, dst, g_u8(ctx, src)); dst++; src++; }
}

/* 0x80344354 (43 instr): backward copy (descending addresses), same alignment, count >= 0x20.  Head bytes down to
 * the destination END's word boundary, blocks of 8 words (descending), up to 7 words, 0..3 tail bytes. */
static void msl_copy_bwd_same(CPUState* ctx, u32 dst, u32 src, u32 n) {
    u32 de = dst + n, se = src + n;
    u32 head = de & 3;
    if (head) {
        n -= head;
        do { de--; se--; g_w8(ctx, de, g_u8(ctx, se)); } while (--head);
    }
    u32 blocks = n >> 5;
    if (blocks) {
        do {
            for (u32 k = 1; k <= 8; k++) g_w32(ctx, de - 4 * k, g_u32(ctx, se - 4 * k));
            de -= 0x20; se -= 0x20;
        } while (--blocks);
    }
    u32 words = (n >> 2) & 7;
    if (words) {
        do { de -= 4; se -= 4; g_w32(ctx, de, g_u32(ctx, se)); } while (--words);
    }
    for (u32 tail = n & 3; tail; tail--) { de--; se--; g_w8(ctx, de, g_u8(ctx, se)); }
}

/* 0x80344290 (49 instr): forward copy where source and destination alignment differ, count >= 0x20.
 * Head bytes to the destination word boundary, then the source is read as aligned words and each destination
 * word is built from two neighbouring source words (shift left by 8*(src&3), or the next word shifted right
 * by the rest), two destination words per round; then one more word if bit 2 of the count is set; then the
 * 0..3 tail bytes copied from the matching source byte. */
static void msl_copy_fwd_shift(CPUState* ctx, u32 dst, u32 src, u32 n) {
    u32 head = (0u - dst) & 3;
    if (head) {
        n -= head;
        do { g_w8(ctx, dst, g_u8(ctx, src)); dst++; src++; } while (--head);
    }
    const u32 rounds_start = n >> 3;
    const u32 phase = src & 3;                    /* byte offset of the source inside its word */
    const u32 left = (src << 3) & 0x18;           /* 8 * phase */
    const u32 right = 32 - left;
    u32 a = src - phase;                          /* address of the last source word loaded */
    u32 cur = g_u32(ctx, a);
    u32 rounds = rounds_start;
    do {
        const u32 next = g_u32(ctx, a + 4);
        g_w32(ctx, dst, ppc_slw(cur, left) | ppc_srw(next, right));
        cur = g_u32(ctx, a + 8);
        g_w32(ctx, dst + 4, ppc_slw(next, left) | ppc_srw(cur, right));
        a += 8; dst += 8;
    } while (--rounds);
    if (n & 4) {
        a += 4;
        const u32 w = g_u32(ctx, a);
        g_w32(ctx, dst, ppc_slw(cur, left) | ppc_srw(w, right));
        dst += 4;
    }
    u32 sp = a + phase;                           /* next source byte */
    for (u32 tail = n & 3; tail; tail--) { g_w8(ctx, dst, g_u8(ctx, sp)); dst++; sp++; }
}

/* 0x803441E0 (44 instr): backward copy where the alignments differ, count >= 0x20.  Mirror image of the
 * forward shifting copy: head bytes down to the destination END's word boundary, then aligned source words
 * from the top, two destination words per round, an extra word if bit 2 of the count is set, then the tail. */
static void msl_copy_bwd_shift(CPUState* ctx, u32 dst, u32 src, u32 n) {
    u32 de = dst + n, se = src + n;
    u32 head = de & 3;
    if (head) {
        n -= head;
        do { de--; se--; g_w8(ctx, de, g_u8(ctx, se)); } while (--head);
    }
    const u32 left = (se << 3) & 0x18;
    const u32 phase = se & 3;
    const u32 right = 32 - left;
    u32 rounds = n >> 3;
    u32 b = se - phase;                           /* aligned word holding the byte below se */
    u32 cur = g_u32(ctx, b);
    do {
        const u32 t = g_u32(ctx, b - 4);
        g_w32(ctx, de - 4, ppc_slw(t, left) | ppc_srw(cur, right));
        cur = g_u32(ctx, b - 8);
        g_w32(ctx, de - 8, ppc_slw(cur, left) | ppc_srw(t, right));
        b -= 8; de -= 8;
    } while (--rounds);
    if (n & 4) {
        b -= 4;
        const u32 w = g_u32(ctx, b);
        g_w32(ctx, de - 4, ppc_slw(w, left) | ppc_srw(cur, right));
        de -= 4;
    }
    u32 sp = b + phase;
    for (u32 tail = n & 3; tail; tail--) { de--; sp--; g_w8(ctx, de, g_u8(ctx, sp)); }
}

/* memcpy(dst, src, n) -> dst.  0x80344114 (51 instr).
 * Direction: the original compares the two addresses through the highest differing bit, which is exactly
 * "dst > src unsigned": dst > src copies BACKWARD (descending), otherwise FORWARD, so overlapping regions
 * behave as memmove when dst < src (forward) and when dst > src (backward).
 * n < 0x20 (unsigned): plain byte loop.  Otherwise: relative alignment equal -> word copies, else the
 * shifting word copies (the four helpers above). */
void port_memcpy(CPUState* ctx) {
    const u32 dst = ctx->gpr[3], src = ctx->gpr[4], n = ctx->gpr[5];
    const int backward = dst > src;
    if (n < 0x20) {
        if (!backward) {
            for (u32 i = 0; i != n; i++) g_w8(ctx, dst + i, g_u8(ctx, src + i));
        } else {
            for (u32 i = n; i != 0; i--) g_w8(ctx, dst + i - 1, g_u8(ctx, src + i - 1));
        }
    } else if (((dst ^ src) & 3) == 0) {
        if (backward) msl_copy_bwd_same(ctx, dst, src, n);
        else          msl_copy_fwd_same(ctx, dst, src, n);
    } else {
        if (backward) msl_copy_bwd_shift(ctx, dst, src, n);
        else          msl_copy_fwd_shift(ctx, dst, src, n);
    }
    ctx->gpr[3] = dst;
}

/* ======================================================================================================
 * memcmp, str*
 * ====================================================================================================== */

/* memcmp(a, b, n) -> 0, 1 or -1.  0x80344070 (19 instr).  Unsigned byte compare of the first differing byte;
 * n == 0 gives 0. */
void port_memcmp(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4], n = ctx->gpr[5];
    u32 r = 0;
    for (u32 i = 0; i != n; i++) {
        const u32 x = g_u8(ctx, a + i), y = g_u8(ctx, b + i);
        if (x != y) { r = x > y ? 1u : 0xFFFFFFFFu; break; }
    }
    ctx->gpr[3] = r;
}

/* strncmp(a, b, n).  0x8034773C (16 instr).  Compares up to n bytes (unsigned); at the first difference the
 * result is the plain byte difference a[i] - b[i] (not just +-1); stops with 0 at a NUL that both strings
 * share. n == 0 gives 0. */
void port_strncmp(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4], n = ctx->gpr[5];
    u32 r = 0;
    for (u32 i = 0; i != n; i++) {
        const u32 x = g_u8(ctx, a + i), y = g_u8(ctx, b + i);
        if (x != y) { r = x - y; break; }
        if (x == 0) break;
    }
    ctx->gpr[3] = r;
}

/* strcmp(a, b).  0x8034777C (74 instr).  Not a plain byte loop: when both strings have the same alignment
 * (mod 4) it compares a word at a time, and a word difference answers -1 / +1 (unsigned word order), while
 * every difference found byte-wise answers the byte difference a[i] - b[i].  Reads whole aligned words, so
 * it may read up to 3 bytes past the end of a string (reads only).
 *   1. first byte: different -> difference.
 *   2. alignments differ -> byte loop.
 *   3. a not word aligned: byte-compare up to the next word boundary (NUL of both -> 0).
 *   4. word loop: a word of `a` that may contain a zero byte (or a byte >= 0x80) drops to the byte loop,
 *      otherwise unequal words -> -1 / +1. */
void port_strcmp(CPUState* ctx) {
    u32 a = ctx->gpr[3], b = ctx->gpr[4];
    u32 c1 = g_u8(ctx, a), c2 = g_u8(ctx, b);
    u32 d = c1 - c2;
    if (d != 0) { ctx->gpr[3] = d; return; }
    const u32 amis = a & 3, bmis = b & 3;
    if (amis == bmis) {
        if (amis != 0) {
            if (c1 == 0) { ctx->gpr[3] = 0; return; }
            for (u32 i = 3 - amis; i != 0; i--) {   /* bytes up to the word boundary (none when amis == 3) */
                a++; b++;
                c1 = g_u8(ctx, a); c2 = g_u8(ctx, b);
                d = c1 - c2;
                if (d != 0) { ctx->gpr[3] = d; return; }
                if (c1 == 0) { ctx->gpr[3] = 0; return; }
            }
            a++; b++;
        }
        for (;;) {                                  /* word loop, both pointers word aligned */
            const u32 w1 = g_u32(ctx, a), w2 = g_u32(ctx, b);
            if (msl_zero_probe(w1) != 0) break;     /* maybe a NUL in this word: finish byte by byte */
            if (w1 != w2) { ctx->gpr[3] = w1 < w2 ? 0xFFFFFFFFu : 1u; return; }
            a += 4; b += 4;
        }
        c1 = g_u8(ctx, a); c2 = g_u8(ctx, b);       /* current byte of the word that tripped the probe */
        d = c1 - c2;
        if (d != 0) { ctx->gpr[3] = d; return; }
    }
    /* byte loop; c1 is the last byte compared (equal in both strings) */
    if (c1 == 0) { ctx->gpr[3] = 0; return; }
    do {
        a++; b++;
        c1 = g_u8(ctx, a); c2 = g_u8(ctx, b);
        d = c1 - c2;
        if (d != 0) { ctx->gpr[3] = d; return; }
    } while (c1 != 0);
    ctx->gpr[3] = 0;
}

/* strcpy(dst, src) -> dst.  0x80347960 (46 instr).  Same-alignment strings are copied a word at a time
 * (after the head bytes up to the source word boundary) as long as the source word cannot contain a NUL
 * (zero probe, see strcmp); the rest, and different-alignment strings, byte by byte up to and including the
 * NUL.  The word loop reads whole aligned source words (up to 3 bytes past the end, reads only). */
void port_strcpy(CPUState* ctx) {
    u32 d = ctx->gpr[3], s = ctx->gpr[4];
    if ((d & 3) == (s & 3)) {
        const u32 phase = s & 3;
        if (phase != 0) {
            u32 c = g_u8(ctx, s);
            g_w8(ctx, d, c);
            if (c == 0) return;
            for (u32 i = 3 - phase; i != 0; i--) {
                s++; d++;
                c = g_u8(ctx, s);
                g_w8(ctx, d, c);
                if (c == 0) return;
            }
            s++; d++;
        }
        u32 w = g_u32(ctx, s);
        if (msl_zero_probe(w) == 0) {
            for (;;) {
                g_w32(ctx, d, w);
                s += 4;
                w = g_u32(ctx, s);
                if (msl_zero_probe(w) != 0) break;
                d += 4;
            }
            d += 4;                                 /* past the last whole word stored */
        }
    }
    u32 c = g_u8(ctx, s);
    g_w8(ctx, d, c);
    while (c != 0) {
        s++; d++;
        c = g_u8(ctx, s);
        g_w8(ctx, d, c);
    }
    /* r3 (the destination) is returned untouched */
}

/* strcat(dst, src) -> dst.  0x803478F0 (11 instr).  Finds the NUL of dst, then copies src up to and including
 * its NUL there, byte by byte. */
void port_strcat(CPUState* ctx) {
    u32 d = ctx->gpr[3], s = ctx->gpr[4];
    while (g_u8(ctx, d) != 0) d++;
    u32 c;
    do {
        c = g_u8(ctx, s);
        g_w8(ctx, d, c);
        s++; d++;
    } while (c != 0);
    /* r3 (the destination) is returned untouched */
}

/* ======================================================================================================
 * 64-bit runtime helpers (arguments r3:r4 = first operand high:low, r5:r6 = second; result r3:r4)
 * ====================================================================================================== */

/* count of leading zero bits of a 64-bit value (hi:lo): the original takes cntlzw of the high word, or of the
 * low word + 32 when the high word is zero (so 64 for zero) */
static inline s32 msl_clz64(u32 hi, u32 lo) {
    if (hi != 0) return (s32)__builtin_clz(hi);
    return lo ? (s32)__builtin_clz(lo) + 32 : 64;
}

/* two's complement negate of hi:lo (subfic lo,0 ; subfze hi) */
static inline void msl_neg64(u32* hi, u32* lo) {
    const u32 borrowless = (*lo == 0);
    *lo = 0u - *lo;
    *hi = ~*hi + borrowless;
}

/* adde x, x, x : x = 2x + carry-in, returns the carry-out */
static inline u32 msl_adde_dbl(u32* x, u32 carry) {
    const u64 s = (u64)*x * 2 + carry;
    *x = (u32)s;
    return (u32)(s >> 32) & 1;
}

typedef struct { u32 qh, ql, rh, rl; int small; } Msl_Div64;

/* The shift-and-subtract divide shared by __div2i, __mod2u and __mod2i (the three have the identical core).
 * a = ah:al, b = bh:bl (already made positive by the signed callers).  a_lz / b_lz are the leading-zero counts:
 * when a_lz > b_lz the dividend is shorter than the divisor -> `small` (quotient 0, remainder = a).
 * Otherwise the dividend is split: the top ctr = 1 + b_lz - a_lz bits start in the remainder register pair
 * (rh:rl), the rest stays in the quotient pair (qh:ql) shifted to the top; ctr rounds then shift the 128-bit
 * chain  rh:rl:qh:ql  left by one through the carry flag, and subtract b from the remainder when the high word
 * of the difference is not negative (signed test!), which sets the carry = the next quotient bit.  When the
 * subtraction is NOT taken the carry stays the carry-out of the subtract, exactly as the original leaves it
 * (this matters for a zero divisor and other out-of-range operands). */
static Msl_Div64 msl_div64_core(u32 ah, u32 al, u32 bh, u32 bl) {
    Msl_Div64 r = { 0, 0, 0, 0, 0 };
    const s32 a_lz = msl_clz64(ah, al);
    const s32 b_lz = msl_clz64(bh, bl);
    if (a_lz > b_lz) { r.small = 1; return r; }
    const s32 t = 64 - (b_lz + 1);                  /* 63 - b_lz */
    const s32 shl = a_lz + t;                       /* how far the dividend moves up into the quotient pair */
    const s32 ctr = (64 - a_lz) - t;                /* rounds = 1 + b_lz - a_lz */
    u32 rh, rl;                                     /* remainder pair = dividend >> ctr */
    if (ctr >= 32) {
        rl = ppc_srw(ah, (u32)(ctr - 32));
        rh = 0;
    } else {
        rl = ppc_srw(al, (u32)ctr) | ppc_slw(ah, (u32)(32 - ctr));
        rh = ppc_srw(ah, (u32)ctr);
    }
    u32 qh, ql;                                     /* dividend << shl */
    if (shl >= 32) {
        qh = ppc_slw(al, (u32)(shl - 32));
        ql = 0;
    } else {
        qh = ppc_slw(ah, (u32)shl) | ppc_srw(al, (u32)(32 - shl));
        ql = ppc_slw(al, (u32)shl);
    }
    u32 carry = 0;
    for (s32 i = 0; i < ctr; i++) {
        carry = msl_adde_dbl(&ql, carry);
        carry = msl_adde_dbl(&qh, carry);
        carry = msl_adde_dbl(&rl, carry);
        carry = msl_adde_dbl(&rh, carry);
        const u32 diff_lo = rl - bl;                                 /* subfc */
        const u32 c1 = rl >= bl;
        const u64 hs = (u64)(u32)~bh + rh + c1;                      /* subfe. */
        const u32 diff_hi = (u32)hs;
        if ((s32)diff_hi < 0) {
            carry = (u32)(hs >> 32) & 1;            /* not taken: the carry-out of the subtract stays */
        } else {
            rl = diff_lo; rh = diff_hi;
            carry = 1;                              /* addic r0,-1,1 */
        }
    }
    carry = msl_adde_dbl(&ql, carry);               /* the last quotient bit */
    msl_adde_dbl(&qh, carry);
    r.qh = qh; r.ql = ql; r.rh = rh; r.rl = rl;
    return r;
}

/* __div2i(a, b) -> a / b, signed 64-bit.  0x80340950 (78 instr).  Negates negative operands, divides with
 * msl_div64_core, negates the quotient when the operand signs differ.  A frame word pair (sign masks of the
 * two operands) is written to the stack at +8 / +0xC like the original.  Division by zero does not trap: the
 * core's result for a zero divisor is returned as it falls out (see core note).  Result r3:r4. */
enum {
    STK_DIV_SIGN_A = 8,     /* frame word: sign mask of the dividend (0 or 0x80000000) */
    STK_DIV_SIGN_B = 0xC,   /* frame word: sign mask of the divisor */
};
void port_div2i(CPUState* ctx) {
    u32 ah = ctx->gpr[3], al = ctx->gpr[4], bh = ctx->gpr[5], bl = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 sa = ah & 0x80000000u;
    if (sa) msl_neg64(&ah, &al);
    g_w32(ctx, sp + STK_DIV_SIGN_A, sa);       /* remember the dividend's sign on the stack */
    const u32 sb = bh & 0x80000000u;
    if (sb) msl_neg64(&bh, &bl);
    g_w32(ctx, sp + STK_DIV_SIGN_B, sb);       /* remember the divisor's sign on the stack */
    const Msl_Div64 d = msl_div64_core(ah, al, bh, bl);
    u32 qh = 0, ql = 0;
    if (!d.small) {
        qh = d.qh; ql = d.ql;
        if ((g_u32(ctx, sp + STK_DIV_SIGN_A) ^ g_u32(ctx, sp + STK_DIV_SIGN_B)) != 0) msl_neg64(&qh, &ql);
    }
    ctx->gpr[3] = qh; ctx->gpr[4] = ql;
    port_frame_leave(ctx, 0x10);
}

/* __mod2u(a, b) -> a % b, 64-bit "unsigned" remainder.  0x80340A88 (57 instr).  No sign handling and no
 * early exit other than a shorter dividend (then the remainder is a itself).  Result r3:r4. */
void port_mod2u(CPUState* ctx) {
    const u32 ah = ctx->gpr[3], al = ctx->gpr[4], bh = ctx->gpr[5], bl = ctx->gpr[6];
    const Msl_Div64 d = msl_div64_core(ah, al, bh, bl);
    if (d.small) return;                            /* r3:r4 stay the dividend */
    ctx->gpr[3] = d.rh; ctx->gpr[4] = d.rl;
}

/* __mod2i(a, b) -> a % b, signed 64-bit remainder (sign follows the dividend).  0x80340B6C (67 instr).
 * Result r3:r4. */
void port_mod2i(CPUState* ctx) {
    u32 ah = ctx->gpr[3], al = ctx->gpr[4], bh = ctx->gpr[5], bl = ctx->gpr[6];
    const int a_neg = (s32)ah < 0;
    if (a_neg) msl_neg64(&ah, &al);
    if ((s32)bh < 0) msl_neg64(&bh, &bl);
    const Msl_Div64 d = msl_div64_core(ah, al, bh, bl);
    u32 rh = ah, rl = al;                           /* a shorter dividend: remainder = (positive) dividend */
    if (!d.small) { rh = d.rh; rl = d.rl; }
    if (a_neg) msl_neg64(&rh, &rl);
    ctx->gpr[3] = rh; ctx->gpr[4] = rl;
}

/* __shl2i(a, n) -> a << n, 64-bit (a = r3:r4, n = r5; PowerPC shift semantics, n >= 64 gives 0).
 * 0x80340C78 (9 instr). */
void port_shl2i(CPUState* ctx) {
    const u32 hi = ctx->gpr[3], lo = ctx->gpr[4], n = ctx->gpr[5];
    ctx->gpr[8] = 32 - n;
    ctx->gpr[9] = n - 32;
    ctx->gpr[10] = ppc_slw(lo, n - 32);
    ctx->gpr[3] = ppc_slw(hi, n) | ppc_srw(lo, 32 - n) | ppc_slw(lo, n - 32);
    ctx->gpr[4] = ppc_slw(lo, n);
}

/* __shr2u(a, n) -> a >> n, 64-bit logical.  0x80340C9C (9 instr). */
void port_shr2u(CPUState* ctx) {
    const u32 hi = ctx->gpr[3], lo = ctx->gpr[4], n = ctx->gpr[5];
    ctx->gpr[8] = 32 - n;
    ctx->gpr[9] = n - 32;
    ctx->gpr[10] = ppc_srw(hi, n - 32);
    ctx->gpr[4] = ppc_srw(lo, n) | ppc_slw(hi, 32 - n) | ppc_srw(hi, n - 32);
    ctx->gpr[3] = ppc_srw(hi, n);
}

/* __shr2i(a, n) -> a >> n, 64-bit arithmetic.  0x80340CC0 (10 instr).  The "shifted past the word" part
 * (sraw of the high word by n-32) is or-ed into the low word only when n - 32 > 0 (signed). */
void port_shr2i(CPUState* ctx) {
    const u32 hi = ctx->gpr[3], lo = ctx->gpr[4], n = ctx->gpr[5];
    ctx->gpr[8] = 32 - n;
    ctx->gpr[9] = n - 32;
    const u32 big = ppc_sraw(hi, n - 32);
    ctx->gpr[10] = big;
    u32 low = ppc_srw(lo, n) | ppc_slw(hi, 32 - n);
    if ((s32)(n - 32) > 0) low |= big;
    ctx->gpr[4] = low;
    ctx->gpr[3] = ppc_sraw(hi, n);
}

/* __ptmf_test(ptmf) -> 1 when any of the three words of the pointer-to-member-function record at r3 is
 * non-zero, else 0.  0x80340680 (12 instr). */
enum { PTMF_WORD0 = 0, PTMF_WORD1 = 4, PTMF_WORD2 = 8 };   /* the three words of the PTMF record */
void port_ptmf_test(CPUState* ctx) {
    const u32 p = ctx->gpr[3];
    const u32 w0 = g_u32(ctx, p + PTMF_WORD0), w1 = g_u32(ctx, p + PTMF_WORD1), w2 = g_u32(ctx, p + PTMF_WORD2);
    ctx->gpr[5] = w0; ctx->gpr[6] = w1; ctx->gpr[7] = w2;
    ctx->gpr[3] = (w0 != 0 || w1 != 0 || w2 != 0) ? 1u : 0u;
}

/* ======================================================================================================
 * Veneers: each is `mflr; stw r0,4(r1); stwu r1,-8(r1); bl target; lwz r0,0xC(r1); addi r1,r1,8; mtlr; blr`.
 * Nothing is loaded into r12 / ctr; the target runs with the argument registers as they were and its r3 is
 * the result.  (The 8-byte frame words are written by the port wrapper.)
 * ====================================================================================================== */

/* strcat_Veneer 0x803A99AC -> strcat 0x803478F0 */
void port_strcat_Veneer(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, SDK_strcat, ctx->gpr[3], ctx->gpr[4]);
}
/* strncmp_Veneer 0x803A9AB8 -> strncmp 0x8034773C */
void port_strncmp_Veneer(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, SDK_strncmp, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5]);
}
/* strcmp_Veneer 0x803A9AD8 -> strcmp 0x8034777C */
void port_strcmp_Veneer(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, SDK_strcmp, ctx->gpr[3], ctx->gpr[4]);
}
/* strcpy_Veneer 0x803A9AF8 -> strcpy 0x80347960 */
void port_strcpy_Veneer(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, SDK_strcpy, ctx->gpr[3], ctx->gpr[4]);
}
/* strlen_Veneer 0x803A9B18 -> strlen 0x80347A18 */
void port_strlen_Veneer(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, SDK_strlen, ctx->gpr[3]);
}
/* memcpy_Veneer 0x803A9B38 -> memcpy 0x80344114 */
void port_memcpy_Veneer(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, SDK_memcpy, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5]);
}
/* memcmp_Veneer 0x803A9B58 -> memcmp 0x80344070 */
void port_memcmp_Veneer(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, SDK_memcmp, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5]);
}
/* memset_Veneer 0x803A9B78 -> memset 0x8000E3E4 */
void port_memset_Veneer(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, SDK_memset, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5]);
}
/* memmove_Veneer 0x803A9B98 -> memmove 0x8000E4CC */
void port_memmove_Veneer(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, SDK_memmove, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5]);
}
