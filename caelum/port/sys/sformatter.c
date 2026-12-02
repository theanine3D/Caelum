/* l6d.c - the Metrowerks MSL scanf engine of the game's DOL (sscanf's formatter and its directive parser), as
 * readable C working on guest memory.
 *
 * Call tree (PAL addresses):
 *   sscanf 0x80346520
 *     -> __sformatter 0x80346674 (ApplyPsoNames: unnamed; the evidence tool shows "__pformatter_inf", a misname)
 *          input procedure: a guest function pointer read_proc(arg, ch, action) - sscanf passes __StringRead 0x803465E4
 *              action 0 = get the next char (-1 at the end), 1 = unget ch, 2 = "at end of input?" (non-zero = yes)
 *          parse_format 0x80347020 (ported here) -> fills the 0x28-byte scan spec record below
 *          __va_arg 0x80340184, __strtoull 0x80348BAC, __strtoul 0x80348FB8, __strtold 0x80347A34
 *          (ApplyPsoNames calls it "__pformatter_inf"), mbtowc 0x80343E44
 *
 * The scan spec record (0x28 bytes, built by parse_format, read in place by __sformatter):
 *   +0x00 suppress        1 = '*' (convert but do not assign)
 *   +0x01 width given     1 = a non-zero field width was written
 *   +0x02 argument size   0 int, 1 hh, 2 h, 3 l, 4 ll, 5 double (lf / le ...), 6 L, 7 wide (%lc %ls %l[)
 *   +0x03 conversion char 0xFF = invalid
 *   +0x04 field width     s32, 0x7FFFFFFF when none
 *   +0x08 char set        32 bytes, a bitmap of the 256 chars (bit c & 7 of byte c >> 3): %[...] and %s
 * The default record is the 10 words at 0x8042EBA0 (0, 0x7FFFFFFF, then zeros).
 */

#include "port.h"

/* Guest memory through the generic accessors (lesson 8 / SDK rule 1): sscanf may be handed any pointers. */
static inline u32 read_u8(CPUState* c, u32 a) { return mem_read8(c, a); }
static inline s32 l6d_rs8(CPUState* c, u32 a) { return (s8)mem_read8(c, a); }
static inline u32 read_u32(CPUState* c, u32 a) { return mem_read32(c, a); }
static inline void write_u8(CPUState* c, u32 a, u32 v) { mem_write8(c, a, (u8)v); }
static inline void write_u16(CPUState* c, u32 a, u32 v) { mem_write16(c, a, (u16)v); }
static inline void write_u32(CPUState* c, u32 a, u32 v) { mem_write32(c, a, v); }

/* ---- addresses ---- */
static const u32 K_ScanParseFormat = 0x80347020u;  /* parse_format(percent, spec_out) -> past the directive */
static const u32 K_VaArg           = 0x80340184u;  /* __va_arg(va_list, type) -> address of the argument */
static const u32 K_Strtoull        = 0x80348BACu;  /* __strtoull(base, max_width, proc, arg, &count, &neg, &overflow) -> r3:r4 */
static const u32 K_Strtoul         = 0x80348FB8u;  /* __strtoul(same arguments) -> r3 */
static const u32 K_Strtold         = SDK___pformatter_inf;  /* __strtold(max_width, proc, arg, &count, &overflow) -> f1 */
static const u32 K_Mbtowc          = 0x80343E44u;  /* mbtowc(dst, src, n) */
static const u32 K_CtypeMap        = G_CTYPE_MAP;  /* __ctype_map[256]: 0x06 = white space, 0x10 = decimal digit */
static const u32 K_ScanSpecDefault = G_SCAN_SPEC_DEFAULT;  /* the default scan spec record (10 words) */
static const u32 K_ScanJumpTable   = G_SCAN_JUMP_TABLE;  /* parse_format's switch table, conversion chars 'E'..'x' */

enum { CT_SPACE = 0x06, CT_DIGIT = 0x10 };

/* the scan spec record offsets (see the file comment) */
enum { SS_SUPPRESS = 0x00, SS_WIDTH_GIVEN = 0x01, SS_ARGSIZE = 0x02, SS_CONV = 0x03, SS_WIDTH = 0x04, SS_CHARSET = 0x08,
       SS_SIZE = 0x28, SS_CHARSET_BYTES = 32 };
/* parse_format's frame (0x40) and its words */
enum { PF_FRAME = 0x40, PF_REC = 8, PF_SAVED_R30 = 0x38, PF_SAVED_R31 = 0x3C };
/* switch-table index range: conversion chars 'E'..'x' (0x45..0x78) -> 0..0x33 */
enum { SCAN_CONV_BASE = 'E', SCAN_CONV_LAST_IDX = 0x33 };
enum { SZ_INT = 0, SZ_CHAR = 1, SZ_SHORT = 2, SZ_LONG = 3, SZ_LLONG = 4, SZ_DOUBLE = 5, SZ_LDOUBLE = 6, SZ_WIDE = 7 };
#define SCONV_BAD 0xFFu

/* read_proc actions */
enum { RP_GET = 0, RP_UNGET = 1, RP_AT_END = 2 };

/* __va_arg type of an int / pointer */
enum { VA_GPR = 1 };

static inline int l6d_ctype(CPUState* ctx, u32 ch, u32 bits) { return (read_u8(ctx, K_CtypeMap + (ch & 0xFF)) & bits) != 0; }

/* ======================================================================================================
 * parse_format (scanf side)
 * ====================================================================================================== */

/* set bit `ch` of a 32-byte char-set bitmap held in a host array (rlwinm ch,29,27,31 = bits 3..7 of the register) */
static inline void l6d_set_bit(u8* set, s32 ch) { set[((u32)ch >> 3) & 0x1F] |= (u8)(1u << ((u32)ch & 7)); }

/* parse_format(percent, spec_out) -> address just past the directive.
 * Reads the scanf directive starting at the '%' at `percent`: '%%', '*' (suppress), a decimal field width (0 is
 * invalid), the size modifier (h hh l ll L) and the conversion, applies MSL's validity rules (invalid -> conv 0xFF;
 * %p becomes %lx, %lf ... become argument size 5, %lc %ls %l[ size 7), builds the char set for %s (everything but
 * white space) and %[...] ('^' negates, a leading ']' is a member, "a-z" ranges), and copies the 0x28-byte record
 * to spec_out.  0x80347020 (364 instr), a leaf with frame 0x40 (the record is assembled at frame +8).
 * ctr: a dispatched conversion leaves ctr = its switch-table target; the %s / %[^ fill loops leave 0. */
void port_sformatter_parse_format(CPUState* ctx) {
    const u32 percent = ctx->gpr[3], out = ctx->gpr[4];
    const u32 caller_sp = ctx->gpr[1], frame = caller_sp - PF_FRAME, rec_at = frame + PF_REC;
    u8 rec[SS_SIZE];
    u32 p = percent;

    /* the leaf's frame words: back chain, saved r31 / r30 (it does not move r1 for us: no calls) */
    write_u32(ctx, frame, caller_sp);
    write_u32(ctx, frame + PF_SAVED_R31, ctx->gpr[31]);
    write_u32(ctx, frame + PF_SAVED_R30, ctx->gpr[30]);

    /* the default record (loaded from memory, as the original's lwz run) */
    for (u32 i = 0; i < SS_SIZE; i += 4) {
        const u32 w = read_u32(ctx, K_ScanSpecDefault + i);
        rec[i] = (u8)(w >> 24); rec[i + 1] = (u8)(w >> 16); rec[i + 2] = (u8)(w >> 8); rec[i + 3] = (u8)w;
    }
    s32 c = l6d_rs8(ctx, ++p);

    if (c == '%') {
        rec[SS_CONV] = '%';
    } else {
        if (c == '*') {
            c = l6d_rs8(ctx, ++p);
            rec[SS_SUPPRESS] = 1;
        }
        int width_zero = 0;
        if (l6d_ctype(ctx, (u32)c, CT_DIGIT)) {
            s32 width = 0;
            do {
                width = c + width * 10 - '0';
                c = l6d_rs8(ctx, ++p);
            } while (l6d_ctype(ctx, (u32)c, CT_DIGIT));
            rec[SS_WIDTH] = (u8)((u32)width >> 24); rec[SS_WIDTH + 1] = (u8)((u32)width >> 16);
            rec[SS_WIDTH + 2] = (u8)((u32)width >> 8); rec[SS_WIDTH + 3] = (u8)width;
            if (width == 0) width_zero = 1;     /* "%0d": invalid, the size and conversion are not even read */
            else rec[SS_WIDTH_GIVEN] = 1;
        }
        if (width_zero) {
            rec[SS_CONV] = SCONV_BAD;
        } else {
            /* size modifier */
            int had_size = 1;
            if (c == 'h') {
                rec[SS_ARGSIZE] = SZ_SHORT;
                if (l6d_rs8(ctx, p + 1) == 'h') { rec[SS_ARGSIZE] = SZ_CHAR; p++; }
            } else if (c == 'l') {
                rec[SS_ARGSIZE] = SZ_LONG;
                if (l6d_rs8(ctx, p + 1) == 'l') { rec[SS_ARGSIZE] = SZ_LLONG; p++; }
            } else if (c == 'L') {
                rec[SS_ARGSIZE] = SZ_LDOUBLE;
            } else {
                had_size = 0;
            }
            if (had_size) c = l6d_rs8(ctx, ++p);

            rec[SS_CONV] = (u8)c;
            const u32 idx = (u32)c - SCAN_CONV_BASE;
            if (idx > SCAN_CONV_LAST_IDX) {
                rec[SS_CONV] = SCONV_BAD;
            } else {
                ctx->ctr = read_u32(ctx, K_ScanJumpTable + idx * 4);   /* the bctr dispatch */
                u8* const set = rec + SS_CHARSET;
                switch (c) {
                case 'd': case 'i': case 'o': case 'u': case 'x': case 'X':
                    if (rec[SS_ARGSIZE] == SZ_LDOUBLE) rec[SS_CONV] = SCONV_BAD;
                    break;
                case 'a': case 'e': case 'f': case 'g': case 'E': case 'G':
                    if (rec[SS_ARGSIZE] == SZ_CHAR || rec[SS_ARGSIZE] == SZ_SHORT || rec[SS_ARGSIZE] == SZ_LLONG)
                        rec[SS_CONV] = SCONV_BAD;
                    else if (rec[SS_ARGSIZE] == SZ_LONG)
                        rec[SS_ARGSIZE] = SZ_DOUBLE;
                    break;
                case 'p':                       /* %p = %lx */
                    rec[SS_ARGSIZE] = SZ_LONG;
                    rec[SS_CONV] = 'x';
                    break;
                case 'c':
                    if (rec[SS_ARGSIZE] == SZ_LONG) rec[SS_ARGSIZE] = SZ_WIDE;
                    else if (rec[SS_ARGSIZE] != SZ_INT) rec[SS_CONV] = SCONV_BAD;
                    break;
                case 's':
                    if (rec[SS_ARGSIZE] == SZ_LONG) rec[SS_ARGSIZE] = SZ_WIDE;
                    else if (rec[SS_ARGSIZE] != SZ_INT) rec[SS_CONV] = SCONV_BAD;
                    /* every char but white space: 0x09..0x0D and ' ' cleared */
                    for (u32 i = 0; i < SS_CHARSET_BYTES; i++) set[i] = 0xFF;
                    ctx->ctr = 0;
                    set[1] = 0xC1;                  /* bits for 0x09..0x0D (bytes 0x08..0x0F) cleared */
                    set[4] = 0xFE;                  /* bit for ' ' 0x20 (byte 4, bit 0) cleared */
                    break;
                case '[': {
                    if (rec[SS_ARGSIZE] == SZ_LONG) rec[SS_ARGSIZE] = SZ_WIDE;
                    else if (rec[SS_ARGSIZE] != SZ_INT) rec[SS_CONV] = SCONV_BAD;
                    s32 ch = l6d_rs8(ctx, ++p);
                    int negate = 0;
                    if (ch == '^') { ch = l6d_rs8(ctx, ++p); negate = 1; }
                    if (ch == ']') {                /* a ']' right after '[' / "[^" is a member */
                        set[']' >> 3] |= 1u << (']' & 7);
                        ch = l6d_rs8(ctx, ++p);
                    }
                    while (ch != 0 && ch != ']') {
                        l6d_set_bit(set, ch);
                        s32 hi = 0;                 /* p[2] is read only after a '-' */
                        if (read_u8(ctx, p + 1) == '-' && (hi = l6d_rs8(ctx, p + 2)) != 0 && hi != ']') {
                            /* a range "lo-hi": the members after lo up to hi (none when hi < lo) */
                            for (s32 r = ch + 1; r <= hi; r++) l6d_set_bit(set, r);
                            p += 3;
                        } else {
                            p += 1;
                        }
                        ch = l6d_rs8(ctx, p);
                    }
                    if (ch == 0) {
                        rec[SS_CONV] = SCONV_BAD;   /* no closing ']' */
                    } else if (negate) {
                        for (u32 i = 0; i < SS_CHARSET_BYTES; i++) set[i] = (u8)~set[i];
                        ctx->ctr = 0;
                    }
                    break;
                }
                case 'n':
                    break;
                default:
                    rec[SS_CONV] = SCONV_BAD;
                    break;
                }
            }
        }
    }

    /* the record in the frame, then its ten words to spec_out */
    for (u32 i = 0; i < SS_SIZE; i++) write_u8(ctx, rec_at + i, rec[i]);
    for (u32 i = 0; i < SS_SIZE; i += 4) write_u32(ctx, out + i, read_u32(ctx, rec_at + i));
    ctx->gpr[3] = p + 1;
}

/* ======================================================================================================
 * __sformatter
 * ====================================================================================================== */

/* __sformatter's frame (0x80) */
enum {
    SF_FRAME    = 0x80,
    SF_LASTCH   = 0x08,  /* byte: the last char read (stb of read_proc's result) */
    SF_OVERFLOW = 0x0C,  /* the converters' overflow flag */
    SF_NEG      = 0x10,  /* __strtoul's "had a '-'" flag */
    SF_COUNT    = 0x14,  /* chars consumed by a conversion */
    SF_SPEC     = 0x18,  /* the scan spec record parse_format fills (0x28 bytes) */
    SF_SAVE     = 0x40   /* stmw r16..r31 */
};

/* What the original keeps in its callee-saved registers r16..r31; written to ctx->gpr before every call so the
 * callees see (and spill) the same values (SDK rule 4), restored to the entry values at the end. */
typedef struct {
    u32 va;          /* r16 va_list */
    u32 aux;         /* r17 the current format char at the top of the loop; the ctype map, the number base or the
                      *     spec address inside some directives */
    u32 ctype;       /* r18 __ctype_map */
    u32 sll_hi;      /* r19 %d/%i ll: the signed result, high word */
    u32 sll_lo;      /* r20                          low word */
    u32 sl;          /* r21 %d/%i: the signed result */
    u32 dest;        /* r22 the destination pointer of the directive (0 = none) */
    u32 ll_hi;       /* r23 __strtoull result, high word */
    u32 ll_lo;       /* r24                    low word */
    u32 l;           /* r25 __strtoul result */
    u32 fmt;         /* r26 format cursor */
    u32 convs;       /* r27 conversions done */
    u32 assigned;    /* r28 conversions assigned (the result) */
    u32 nread;       /* r29 input chars consumed (what %n stores) */
    u32 proc;        /* r30 read_proc */
    u32 arg;         /* r31 read_proc's argument */
} SfRegs;

static void l6d_sync(CPUState* ctx, const SfRegs* s) {
    ctx->gpr[16] = s->va;     ctx->gpr[17] = s->aux;    ctx->gpr[18] = s->ctype;  ctx->gpr[19] = s->sll_hi;
    ctx->gpr[20] = s->sll_lo; ctx->gpr[21] = s->sl;     ctx->gpr[22] = s->dest;   ctx->gpr[23] = s->ll_hi;
    ctx->gpr[24] = s->ll_lo;  ctx->gpr[25] = s->l;      ctx->gpr[26] = s->fmt;    ctx->gpr[27] = s->convs;
    ctx->gpr[28] = s->assigned; ctx->gpr[29] = s->nread; ctx->gpr[30] = s->proc;  ctx->gpr[31] = s->arg;
}

/* one call of the input procedure (the original calls through r12 / ctr) */
static u32 l6d_proc(CPUState* ctx, const SfRegs* s, u32 ch, u32 action) {
    l6d_sync(ctx, s);
    ctx->gpr[12] = s->proc;
    ctx->ctr = s->proc;
    return guest_call(ctx, s->proc, s->arg, ch, action);
}
static inline u32 l6d_get(CPUState* ctx, const SfRegs* s) { return l6d_proc(ctx, s, 0, RP_GET); }
/* unget: the char is passed sign-extended from its low byte */
static inline void l6d_unget(CPUState* ctx, const SfRegs* s, u32 ch) { l6d_proc(ctx, s, (u32)(s32)(s8)ch, RP_UNGET); }

/* is char `ch` (read_proc's raw result) in the spec's char set? */
static inline int l6d_in_set(CPUState* ctx, u32 spec, u32 ch) {
    return (read_u8(ctx, spec + SS_CHARSET + ((ch >> 3) & 0x1F)) & (1u << (ch & 7))) != 0;
}

/* store an integer result by argument size (sizes 5.. store nothing) */
static void l6d_store_int(CPUState* ctx, u32 dest, u32 size, u32 v, u32 hi, u32 lo) {
    switch (size) {
    case SZ_INT:   write_u32(ctx, dest, v); break;
    case SZ_CHAR:  write_u8(ctx, dest, v); break;
    case SZ_SHORT: write_u16(ctx, dest, v); break;
    case SZ_LONG:  write_u32(ctx, dest, v); break;
    case SZ_LLONG: write_u32(ctx, dest + 4, lo); write_u32(ctx, dest, hi); break;
    default: break;
    }
}

/* %d %i (is_signed) and %o %u %x %X: convert with __strtoull (ll) or __strtoul in `base`; 0 = no digits */
static int l6d_scan_int(CPUState* ctx, SfRegs* s, u32 sp, u32 base, int is_signed) {
    const u32 spec = sp + SF_SPEC;
    s->aux = base;
    if (read_u8(ctx, spec + SS_ARGSIZE) == SZ_LLONG) {
        l6d_sync(ctx, s);
        const u32 hi = guest_call(ctx, K_Strtoull, base, read_u32(ctx, spec + SS_WIDTH), s->proc, s->arg,
                                  sp + SF_COUNT, sp + SF_NEG, sp + SF_OVERFLOW);
        s->ll_lo = ctx->gpr[4];
        s->ll_hi = hi;
    }
    if (read_u8(ctx, spec + SS_ARGSIZE) != SZ_LLONG) {
        l6d_sync(ctx, s);
        s->l = guest_call(ctx, K_Strtoul, base, read_u32(ctx, spec + SS_WIDTH), s->proc, s->arg,
                          sp + SF_COUNT, sp + SF_NEG, sp + SF_OVERFLOW);
    }
    const u32 count = read_u32(ctx, sp + SF_COUNT);
    if (count == 0) return 0;

    if (is_signed) {
        const u32 size = read_u8(ctx, spec + SS_ARGSIZE);
        s->nread += count;
        if (size == SZ_LLONG) {
            if (read_u32(ctx, sp + SF_NEG) != 0) {
                s->sll_lo = 0u - s->ll_lo;                      /* 64-bit negate (subfic / subfze) */
                s->sll_hi = ~s->ll_hi + (s->ll_lo == 0);
            } else {
                s->sll_lo = s->ll_lo;
                s->sll_hi = s->ll_hi;
            }
        } else {
            s->sl = (read_u32(ctx, sp + SF_NEG) != 0) ? 0u - s->l : s->l;
        }
        if (s->dest != 0) {
            l6d_store_int(ctx, s->dest, size, s->sl, s->sll_hi, s->sll_lo);
            s->assigned++;
        }
    } else {
        s->nread += count;
        if (read_u32(ctx, sp + SF_NEG) != 0) {
            if (read_u8(ctx, spec + SS_ARGSIZE) == SZ_LLONG) {
                const u32 lo = s->ll_lo;
                s->ll_lo = 0u - lo;
                s->ll_hi = ~s->ll_hi + (lo == 0);
            } else {
                s->l = 0u - s->l;
            }
        }
        if (s->dest != 0) {
            l6d_store_int(ctx, s->dest, read_u8(ctx, spec + SS_ARGSIZE), s->l, s->ll_hi, s->ll_lo);
            s->assigned++;
        }
    }
    s->convs++;
    return 1;
}

/* %e %f %g %E %G %a: __strtold; f1 stays the converter's result (the original never changes it) */
static int l6d_scan_float(CPUState* ctx, SfRegs* s, u32 sp) {
    const u32 spec = sp + SF_SPEC;
    l6d_sync(ctx, s);
    guest_call(ctx, K_Strtold, read_u32(ctx, spec + SS_WIDTH), s->proc, s->arg, sp + SF_COUNT, sp + SF_OVERFLOW);
    const u32 count = read_u32(ctx, sp + SF_COUNT);
    if (count == 0) return 0;
    s->nread += count;
    if (s->dest != 0) {
        const u32 size = read_u8(ctx, spec + SS_ARGSIZE);
        if (size == SZ_INT) {                               /* float: frsp + stfs */
            union { f32 f; u32 u; } x = { (f32)ctx->fpr[1] };
            write_u32(ctx, s->dest, x.u);
        } else if (size == SZ_DOUBLE || size == SZ_LDOUBLE) {   /* stfd */
            union { f64 d; u64 u; } x = { ctx->fpr[1] };
            write_u32(ctx, s->dest, (u32)(x.u >> 32));
            write_u32(ctx, s->dest + 4, (u32)x.u);
        }
        s->assigned++;
    }
    s->convs++;
    return 1;
}

/* %c: `width` chars (1 when none given), no white-space skipping */
static int l6d_scan_chars(CPUState* ctx, SfRegs* s, u32 sp) {
    const u32 spec = sp + SF_SPEC;
    if (read_u8(ctx, spec + SS_WIDTH_GIVEN) == 0) write_u32(ctx, spec + SS_WIDTH, 1);
    write_u32(ctx, sp + SF_COUNT, 0);
    if (s->dest != 0) {
        for (;;) {
            const u32 w = read_u32(ctx, spec + SS_WIDTH);
            write_u32(ctx, spec + SS_WIDTH, w - 1);
            if (w == 0) break;
            const u32 ch = l6d_get(ctx, s);
            if (ch == 0xFFFFFFFFu) break;                   /* end of input (the whole word is compared) */
            write_u8(ctx, sp + SF_LASTCH, ch);
            if (read_u8(ctx, spec + SS_ARGSIZE) == SZ_WIDE) {
                l6d_sync(ctx, s);
                guest_call(ctx, K_Mbtowc, s->dest, sp + SF_LASTCH, 1);
                s->dest += 1;                               /* (sic: one byte per wide char) */
            } else {
                write_u8(ctx, s->dest, ch);
                s->dest += 1;
            }
            write_u32(ctx, sp + SF_COUNT, read_u32(ctx, sp + SF_COUNT) + 1);
        }
        const u32 count = read_u32(ctx, sp + SF_COUNT);
        if (count == 0) return 0;
        s->nread += count;
        s->assigned++;
    } else {
        for (;;) {
            const u32 w = read_u32(ctx, spec + SS_WIDTH);
            write_u32(ctx, spec + SS_WIDTH, w - 1);
            if (w == 0) break;
            const u32 ch = l6d_get(ctx, s);
            write_u8(ctx, sp + SF_LASTCH, ch);
            if ((s8)ch == -1) break;                        /* here a 0xFF char also stops */
            write_u32(ctx, sp + SF_COUNT, read_u32(ctx, sp + SF_COUNT) + 1);
        }
        if (read_u32(ctx, sp + SF_COUNT) == 0) return 0;
        /* (a suppressed %c does not add to the %n count) */
    }
    s->convs++;
    return 1;
}

/* %[...] (and the tail of %s): the longest run of set members, at most `width` chars */
static int l6d_scan_set(CPUState* ctx, SfRegs* s, u32 sp) {
    const u32 spec = sp + SF_SPEC;
    s->aux = spec;
    write_u32(ctx, sp + SF_COUNT, 0);
    if (s->dest != 0) {
        for (;;) {
            const u32 w = read_u32(ctx, spec + SS_WIDTH);
            write_u32(ctx, spec + SS_WIDTH, w - 1);
            if (w == 0) break;
            const u32 ch = l6d_get(ctx, s);
            write_u8(ctx, sp + SF_LASTCH, ch);
            if ((s8)ch == -1) break;
            if (!l6d_in_set(ctx, spec, ch)) break;
            if (read_u8(ctx, spec + SS_ARGSIZE) == SZ_WIDE) {
                l6d_sync(ctx, s);
                guest_call(ctx, K_Mbtowc, s->dest, sp + SF_LASTCH, 1);
                s->dest += 2;
            } else {
                write_u8(ctx, s->dest, ch);
                s->dest += 1;
            }
            write_u32(ctx, sp + SF_COUNT, read_u32(ctx, sp + SF_COUNT) + 1);
        }
        const u32 count = read_u32(ctx, sp + SF_COUNT);
        if (count == 0) {
            l6d_unget(ctx, s, read_u8(ctx, sp + SF_LASTCH));
            return 0;
        }
        s->nread += count;
        if (read_u8(ctx, spec + SS_ARGSIZE) == SZ_WIDE) write_u16(ctx, s->dest, 0);
        else write_u8(ctx, s->dest, 0);
        s->assigned++;
    } else {
        for (;;) {
            const u32 w = read_u32(ctx, spec + SS_WIDTH);
            write_u32(ctx, spec + SS_WIDTH, w - 1);
            if (w == 0) break;
            const u32 ch = l6d_get(ctx, s);
            write_u8(ctx, sp + SF_LASTCH, ch);
            if ((s8)ch == -1) break;
            if (!l6d_in_set(ctx, spec, ch)) break;
            write_u32(ctx, sp + SF_COUNT, read_u32(ctx, sp + SF_COUNT) + 1);
        }
        const u32 count = read_u32(ctx, sp + SF_COUNT);
        if (count == 0) {
            l6d_unget(ctx, s, read_u8(ctx, sp + SF_LASTCH));
            return 0;
        }
        s->nread += count;
    }
    /* the char that ended the run goes back, unless the width ran out */
    if ((s32)read_u32(ctx, spec + SS_WIDTH) >= 0) l6d_unget(ctx, s, read_u8(ctx, sp + SF_LASTCH));
    s->convs++;
    return 1;
}

/* one directive at the '%' under the cursor; 0 = scanning ends */
static int l6d_directive(CPUState* ctx, SfRegs* s, u32 sp) {
    const u32 spec = sp + SF_SPEC;
    l6d_sync(ctx, s);
    s->fmt = guest_call(ctx, K_ScanParseFormat, s->fmt, spec);

    if (read_u8(ctx, spec + SS_SUPPRESS) == 0 && read_u8(ctx, spec + SS_CONV) != '%') {
        l6d_sync(ctx, s);
        s->dest = read_u32(ctx, guest_call(ctx, K_VaArg, s->va, VA_GPR));
    } else {
        s->dest = 0;
    }
    if (read_u8(ctx, spec + SS_CONV) != 'n' && l6d_proc(ctx, s, 0, RP_AT_END) != 0) return 0;

    switch (read_u8(ctx, spec + SS_CONV)) {
    case 'd': return l6d_scan_int(ctx, s, sp, 10, 1);
    case 'i': return l6d_scan_int(ctx, s, sp, 0, 1);
    case 'o': return l6d_scan_int(ctx, s, sp, 8, 0);
    case 'u': return l6d_scan_int(ctx, s, sp, 10, 0);
    case 'x': case 'X': return l6d_scan_int(ctx, s, sp, 16, 0);
    case 'a': case 'e': case 'f': case 'g': case 'E': case 'G':
        return l6d_scan_float(ctx, s, sp);
    case 'c':
        return l6d_scan_chars(ctx, s, sp);
    case '%': {
        /* "%%": skip white space, then a literal '%' */
        s->aux = s->ctype;
        u32 ch;
        for (;;) {
            ch = l6d_get(ctx, s);
            write_u8(ctx, sp + SF_LASTCH, ch);
            if (!l6d_ctype(ctx, ch, CT_SPACE)) break;
            s->nread++;
        }
        if ((s8)ch == '%') { s->nread++; return 1; }
        l6d_unget(ctx, s, ch);
        return 0;
    }
    case 's': {
        /* skip white space, put the first other char back, then scan the "not white space" set */
        write_u8(ctx, sp + SF_LASTCH, l6d_get(ctx, s));   /* (this first get still sees r17 = '%') */
        s->aux = s->ctype;
        while (l6d_ctype(ctx, read_u8(ctx, sp + SF_LASTCH), CT_SPACE)) {
            s->nread++;
            write_u8(ctx, sp + SF_LASTCH, l6d_get(ctx, s));
        }
        l6d_unget(ctx, s, read_u8(ctx, sp + SF_LASTCH));
        return l6d_scan_set(ctx, s, sp);
    }
    case '[':
        return l6d_scan_set(ctx, s, sp);
    case 'n': {
        /* store the input count so far; not a conversion */
        if (s->dest != 0) {
            const u32 n = s->nread;
            switch (read_u8(ctx, spec + SS_ARGSIZE)) {
            case SZ_INT:   write_u32(ctx, s->dest, n); break;
            case SZ_CHAR:  write_u8(ctx, s->dest, n); break;
            case SZ_SHORT: write_u16(ctx, s->dest, n); break;
            case SZ_LONG:  write_u32(ctx, s->dest, n); break;
            case SZ_LLONG: write_u32(ctx, s->dest + 4, n); write_u32(ctx, s->dest, (u32)((s32)n >> 31)); break;
            default: break;
            }
        }
        return 1;
    }
    default:                                    /* invalid ('F', 0xFF ...) */
        return 0;
    }
}

/* __sformatter(read_proc, proc_arg, format, va_list) -> the number of assigned conversions, or -1 when the input
 * ended before the first conversion.  MSL's scanf engine: white space in the format skips any white space of the
 * input, other literal chars must match, and each directive converts input through the integer / float converters
 * and stores the result through the next pointer argument (unless suppressed).  Input comes from
 * read_proc(proc_arg, ch, action) (a guest function, called with exactly the original sequence of get / unget /
 * end-of-input queries).  0x80346674 (619 instr), frame 0x80.  r3 = the result; f1 = whatever the last callee left. */
void port_sformatter(CPUState* ctx) {
    const u32 entry_lr = ctx->lr;
    u32 saved[16];
    for (int i = 0; i < 16; i++) saved[i] = ctx->gpr[16 + i];

    SfRegs s;
    s.proc = ctx->gpr[3];
    s.arg = ctx->gpr[4];
    s.fmt = ctx->gpr[5];
    s.va = ctx->gpr[6];
    s.ctype = K_CtypeMap;
    s.convs = s.assigned = s.nread = 0;
    /* registers not yet assigned keep the caller's values */
    s.aux = ctx->gpr[17];
    s.sll_hi = ctx->gpr[19]; s.sll_lo = ctx->gpr[20]; s.sl = ctx->gpr[21]; s.dest = ctx->gpr[22];
    s.ll_hi = ctx->gpr[23]; s.ll_lo = ctx->gpr[24]; s.l = ctx->gpr[25];

    const u32 sp = port_frame_enter(ctx, SF_FRAME);

    for (;;) {
        const s32 c = l6d_rs8(ctx, s.fmt);
        s.aux = (u32)c;
        if (c == 0) break;

        if (l6d_ctype(ctx, (u32)c, CT_SPACE)) {
            /* white space in the format: skip all of it there and in the input */
            do s.fmt++; while (l6d_ctype(ctx, read_u8(ctx, s.fmt), CT_SPACE));
            s.aux = s.ctype;
            u32 ch;
            for (;;) {
                ch = l6d_get(ctx, &s);
                write_u8(ctx, sp + SF_LASTCH, ch);
                if (!l6d_ctype(ctx, ch, CT_SPACE)) break;
                s.nread++;
            }
            l6d_unget(ctx, &s, ch);
        } else if (c != '%') {
            /* a literal char must match the input */
            const u32 ch = l6d_get(ctx, &s);
            write_u8(ctx, sp + SF_LASTCH, ch);
            if (((u32)c & 0xFF) == (u32)(s32)(s8)ch) {
                s.nread++;
                s.fmt++;
            } else {
                l6d_unget(ctx, &s, ch);
                break;
            }
        } else if (!l6d_directive(ctx, &s, sp)) {
            break;
        }
    }

    /* -1 only when the input is used up and nothing was converted */
    const u32 at_end = l6d_proc(ctx, &s, 0, RP_AT_END);
    const u32 result = (at_end != 0 && s.convs == 0) ? 0xFFFFFFFFu : s.assigned;

    port_frame_leave(ctx, SF_FRAME);
    for (int i = 0; i < 16; i++) ctx->gpr[16 + i] = saved[i];
    ctx->lr = ctx->gpr[0] = entry_lr;
    ctx->gpr[3] = result;
}
