/* msl3.c - the Metrowerks MSL printf family of the game's DOL (sprintf / snprintf and the formatter
 * engine under them), as readable C working on guest memory.
 *
 * Call tree (PAL addresses):
 *   sprintf 0x803444D0 / snprintf 0x803445B0
 *     -> __pformatter 0x8034483C (ApplyPsoNames calls it "strtod"; it is MSL's __pformatter)
 *          output procedure: a guest function pointer (sprintf/snprintf pass __StringWrite 0x80344778)
 *          strchr 0x8034770C, strlen 0x80347A18 (already ported elsewhere: port_strlen)
 *          parse_format 0x80345FFC -> __va_arg 0x80340184
 *          long2str 0x80345DDC, longlong2str 0x80345B00 (-> __mod2u 0x80340A88, __div2u 0x80340864)
 *          float2str 0x80344FB0 (-> __num2dec 0x80342090, round_decimal 0x8034569C, strcpy 0x80347960)
 *              __num2dec is NOT ported: it stays the recompiled original reached with guest_call, so every
 *              %e %f %g digit comes from MSL's own decimal conversion
 *          double2hex 0x803457C8 (%a, NOT ported)
 *          wcstombs 0x80343D00 (%ls, NOT ported), memchr 0x803440E8
 *
 * Every helper is still called through guest_call (in the original order, with the original arguments),
 * so the ports here can be enabled one at a time; the output procedure is called with exactly the
 * original chunk sequence.
 *
 * The format spec record (16 bytes, built by parse_format, copied by value to the converters):
 *   +0 justification  0 = left ('-'), 1 = right (default), 2 = zero fill ('0')
 *   +1 sign           0 = only '-', 1 = '+', 2 = ' '
 *   +2 precision given (1 = a '.' was seen and the precision is not negative)
 *   +3 alternate form ('#')
 *   +4 argument size  0 int, 1 hh, 2 h, 3 l, 4 ll, 5 L, 6 wide (%lc / %ls)
 *   +5 conversion char (0xFF = invalid)
 *   +6..7 never written (whatever the parse_format frame held)
 *   +8 field width (s32), +0xC precision (s32)
 */

#include "port.h"

/* Guest memory through the generic accessors (DolRecomp core/cpu.h mem_readN / mem_writeN), not port.h's g_* (lesson 8):
 * sprintf may be handed destination buffers anywhere (locked-cache scratchpad 0xE0000000, uncached 0xC0000000). */
static inline u32 read_u8(CPUState* c, u32 a) { return mem_read8(c, a); }
static inline u32 read_u16(CPUState* c, u32 a) { return mem_read16(c, a); }
static inline u32 read_u32(CPUState* c, u32 a) { return mem_read32(c, a); }
static inline s32 msl3_rs8(CPUState* c, u32 a) { return (s8)mem_read8(c, a); }
static inline s32 msl3_rs16(CPUState* c, u32 a) { return (s16)mem_read16(c, a); }
static inline void write_u8(CPUState* c, u32 a, u32 v) { mem_write8(c, a, (u8)v); }
static inline void write_u16(CPUState* c, u32 a, u32 v) { mem_write16(c, a, (u16)v); }
static inline void write_u32(CPUState* c, u32 a, u32 v) { mem_write32(c, a, v); }
#define g_u8  read_u8
#define g_u16 read_u16
#define g_u32 read_u32
#define g_s8  msl3_rs8
#define g_s16 msl3_rs16
#define g_w8  write_u8
#define g_w16 write_u16
#define g_w32 write_u32

/* ---- addresses ---- */
static const u32 K_StringWrite  = 0x80344778u;  /* __StringWrite(OutStr*, src, len) - the output procedure of sprintf/snprintf */
static const u32 K_PFormatter   = SDK_strtod;  /* __pformatter(proc, proc_arg, format, va_list*) */
static const u32 K_Memmove      = SDK_memmove;
static const u32 K_Strchr       = 0x8034770Cu;
static const u32 K_Strlen       = SDK_strlen;
static const u32 K_Memchr       = 0x803440E8u;
static const u32 K_ParseFormat  = 0x80345FFCu;
static const u32 K_VaArg        = 0x80340184u;
static const u32 K_Long2Str     = 0x80345DDCu;
static const u32 K_LongLong2Str = 0x80345B00u;
static const u32 K_Float2Str    = SDK___strtod_special;
static const u32 K_Double2Hex   = SDK___strtod_special2;
static const u32 K_Wcstombs     = 0x80343D00u;
static const u32 K_Mod2u        = SDK___mod2u;  /* 64-bit unsigned remainder, r3:r4 % r5:r6 -> r3:r4 */
static const u32 K_Div2u        = 0x80340864u;  /* 64-bit unsigned quotient,  r3:r4 / r5:r6 -> r3:r4 */
static const u32 K_CtypeMap     = G_CTYPE_MAP;  /* __ctype_map[256]; bit 0x10 = decimal digit */
static const u32 K_NullString   = G_NULL_STRING;  /* what %s prints for a NULL char pointer */
static const u32 K_NullWString  = 0x80581F20u - 0x6318u;   /* r13-0x6318: what %ls converts for a NULL wchar_t pointer */

/* the spec record offsets (see the file comment) */
enum {
    SPEC_JUSTIFY = 0, SPEC_SIGN = 1, SPEC_PREC_GIVEN = 2, SPEC_ALT = 3, SPEC_ARGSIZE = 4, SPEC_CONV = 5,
    SPEC_WIDTH = 8, SPEC_PREC = 0xC
};
enum { JUSTIFY_LEFT = 0, JUSTIFY_RIGHT = 1, JUSTIFY_ZERO = 2 };
enum { SIGN_MINUS = 0, SIGN_PLUS = 1, SIGN_SPACE = 2 };
enum { ARG_INT = 0, ARG_CHAR = 1, ARG_SHORT = 2, ARG_LONG = 3, ARG_LLONG = 4, ARG_LDOUBLE = 5, ARG_WIDE = 6 };
#define CONV_BAD 0xFFu

/* limits and magic numbers of the formatter */
#define PF_MAX_TEXT      0x1FD   /* longest converted number text (width/precision) the 0x200-byte buffers hold */
#define CTYPE_DIGIT      0x10    /* __ctype_map bit: decimal digit */
#define CTYPE_UPPER      0x80    /* __ctype_map bit: upper-case letter (selects INF/NAN case) */
#define HEX_LOWER_BASE   0x57    /* digit value 10 + 0x57 = 'a' */
#define HEX_UPPER_BASE   0x37    /* digit value 10 + 0x37 = 'A' */
#define WCSTOMBS_MAX     0x200   /* byte limit passed to wcstombs for %ls */
#define FLOAT_DIGITS_MAX 0x20    /* digit count in the decform handed to __num2dec */

/* __va_arg types */
enum { VA_AGGREGATE = 0, VA_GPR = 1, VA_GPR_PAIR = 2, VA_FPR = 3 };

/* the PowerPC SysV va_list record: +0 gpr count (byte), +1 fpr count (byte), +4 overflow_arg_area, +8 reg_save_area.
 * The register save area holds r3..r10 at +0..+0x1C and f1..f8 (doubles) at +0x20..+0x58. */
enum { VA_GPR_COUNT = 0, VA_FPR_COUNT = 1, VA_OVERFLOW = 4, VA_REG_SAVE = 8 };

/* copy a 16-byte spec record (four words, as the by-value struct copies of the original) */
static void msl3_copy_spec(CPUState* ctx, u32 dst, u32 src) {
    const u32 w0 = g_u32(ctx, src), w1 = g_u32(ctx, src + 4), w2 = g_u32(ctx, src + 8), w3 = g_u32(ctx, src + 12);
    g_w32(ctx, dst, w0); g_w32(ctx, dst + 4, w1); g_w32(ctx, dst + 8, w2); g_w32(ctx, dst + 12, w3);
}

/* a double stored in guest memory (big-endian bits) */
static f64 msl3_rd64(CPUState* ctx, u32 a) {
    union { u64 u; f64 d; } x;
    x.u = ((u64)g_u32(ctx, a) << 32) | g_u32(ctx, a + 4);
    return x.d;
}
static void msl3_wd64(CPUState* ctx, u32 a, f64 d) {
    union { f64 d; u64 u; } x = { d };
    g_w32(ctx, a, (u32)(x.u >> 32));
    g_w32(ctx, a + 4, (u32)x.u);
}

/* ======================================================================================================
 * small leaf helpers
 * ====================================================================================================== */

/* strchr(s, c) -> address of the first byte == (u8)c, or of the terminating NUL when c is 0, else 0.
 * 0x8034770C (12 instr). */
void port_strchr(CPUState* ctx) {
    u32 p = ctx->gpr[3];
    const u32 c = ctx->gpr[4] & 0xFF;
    for (;; p++) {
        const u32 ch = g_u8(ctx, p);
        if (ch == 0) break;
        if (ch == c) { ctx->gpr[3] = p; return; }
    }
    ctx->gpr[3] = (c == 0) ? p : 0;
}

/* memchr(s, c, n) -> address of the first of the n bytes == (u8)c, or 0.  0x803440E8 (11 instr).
 * The count is unsigned (n + 1 wraps: n = 0xFFFFFFFF scans 0xFFFFFFFF bytes, as the original). */
void port_memchr(CPUState* ctx) {
    u32 p = ctx->gpr[3];
    const u32 c = ctx->gpr[4] & 0xFF;
    for (u32 n = ctx->gpr[5]; n != 0; n--, p++) {
        if (g_u8(ctx, p) == c) { ctx->gpr[3] = p; return; }
    }
    ctx->gpr[3] = 0;
}

/* __va_arg(list, type) -> guest address of the next variadic argument of that type (MSL's PowerPC va_arg).
 * 0x80340184 (50 instr).
 *   type 1 (int / pointer): next gpr slot (4 bytes) while gpr count < 8, else the overflow area (4-aligned);
 *   type 2 (long long):     an aligned gpr PAIR (an odd count skips one register) while the count < 7, else the
 *                           overflow area (8-aligned); the count becomes 8 once the overflow area is used;
 *   type 3 (double):        next fpr slot (8 bytes, at save area + 0x20) while fpr count < 8, else overflow (8-aligned);
 *   type 0 (aggregate):     like type 1, and the slot holds a POINTER to the argument, which is returned. */
void port_va_arg(CPUState* ctx) {
    const u32 list = ctx->gpr[3];
    const s32 type = (s32)ctx->gpr[4];
    u32 counter_at = list + VA_GPR_COUNT;
    u32 n = (u32)(s32)(s8)g_u8(ctx, list + VA_GPR_COUNT);
    s32 max = 8;
    u32 size = 4, step = 1, skip = 0, area_off = 0, slot = 4;
    if (type == VA_FPR) {
        n = (u32)(s32)(s8)g_u8(ctx, list + VA_FPR_COUNT);
        counter_at = list + VA_FPR_COUNT;
        size = 8; area_off = 0x20; slot = 8;
    }
    if (type == VA_GPR_PAIR) {
        size = 8; max = 7;
        if (n & 1) skip = 1;
        step = 2;
    }
    u32 addr;
    if ((s32)n < max) {
        n += skip;
        const u32 save = g_u32(ctx, list + VA_REG_SAVE);
        g_w8(ctx, counter_at, n + step);
        addr = save + area_off + n * slot;
    } else {
        g_w8(ctx, counter_at, 8);
        addr = (g_u32(ctx, list + VA_OVERFLOW) + size - 1) & ~(size - 1);
        g_w32(ctx, list + VA_OVERFLOW, addr + size);
    }
    if (type == VA_AGGREGATE) addr = g_u32(ctx, addr);
    ctx->gpr[3] = addr;
}

/* ======================================================================================================
 * the output procedure of sprintf / snprintf
 * ====================================================================================================== */

/* the OutStr record sprintf/snprintf build on their stack */
enum { OUTSTR_BUF = 0, OUTSTR_MAX = 4, OUTSTR_COUNT = 8 };

/* __StringWrite(out, src, len) -> 1.  Appends at most (max - count) of the len bytes at src to out->buf + count
 * with memmove, and advances count by what was copied (sprintf passes max = 0xFFFFFFFF, snprintf the buffer size).
 * 0x80344778 (27 instr). */
void port_StringWrite(CPUState* ctx) {
    const u32 out = ctx->gpr[3], src = ctx->gpr[4], len = ctx->gpr[5];
    const u32 count = g_u32(ctx, out + OUTSTR_COUNT);
    const u32 max = g_u32(ctx, out + OUTSTR_MAX);
    const u32 n = (count + len > max) ? max - count : len;
    guest_call(ctx, K_Memmove, g_u32(ctx, out + OUTSTR_BUF) + count, src, n);
    g_w32(ctx, out + OUTSTR_COUNT, g_u32(ctx, out + OUTSTR_COUNT) + n);
    ctx->gpr[3] = 1;
}

/* ======================================================================================================
 * parse_format
 * ====================================================================================================== */

/* parse_format(percent, va_list, spec_out) -> address just past the conversion character.
 * Reads the flags, width ('*' takes an int argument, a negative one means '-' and its magnitude), precision
 * ('.', '*' or digits; a negative '*' precision counts as none), size modifier (h hh l ll L) and conversion of
 * the directive starting at the '%' at `percent`, applies MSL's defaults and validity rules (invalid -> conv 0xFF),
 * and writes the 16-byte spec record to spec_out.  0x80345FFC (321 instr), frame 0x30.
 * The record is assembled in the frame at +8 (its bytes +6/+7 at frame +0xE/+0xF are never written: the copy to
 * spec_out carries whatever the stack held there, as the original). */
void port_pformatter_parse_format(CPUState* ctx) {
    const u32 percent = ctx->gpr[3], va = ctx->gpr[4], out = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x30);
    const u32 rec = sp + 8;                     /* the record under construction */
    u32 justify = JUSTIFY_RIGHT, sign = SIGN_MINUS, prec_given = 0, alt = 0, argsize = ARG_INT, conv;
    s32 width = 0, prec = 0;
    u32 p = percent + 1;
    s32 c = g_s8(ctx, p);

    if (c == '%') {
        conv = '%';
    } else {
        /* flags */
        for (;;) {
            if (c == '-') justify = JUSTIFY_LEFT;
            else if (c == '+') sign = SIGN_PLUS;
            else if (c == ' ') { if (sign != SIGN_PLUS) sign = SIGN_SPACE; }
            else if (c == '#') alt = 1;
            else if (c == '0') { if (justify != JUSTIFY_LEFT) justify = JUSTIFY_ZERO; }
            else break;
            c = g_s8(ctx, ++p);
        }
        /* field width */
        if (c == '*') {
            width = (s32)g_u32(ctx, guest_call(ctx, K_VaArg, va, VA_GPR));
            if (width < 0) { justify = JUSTIFY_LEFT; width = -width; }
            c = g_s8(ctx, ++p);
        } else {
            while (g_u8(ctx, K_CtypeMap + (u32)(c & 0xFF)) & CTYPE_DIGIT) {
                width = width * 10 + c - '0';
                c = g_s8(ctx, ++p);
            }
        }
        if (width > PF_MAX_TEXT) {
            conv = CONV_BAD;                    /* too wide: give up on this directive */
        } else {
            /* precision */
            if (c == '.') {
                c = g_s8(ctx, ++p);
                prec_given = 1;
                if (c == '*') {
                    prec = (s32)g_u32(ctx, guest_call(ctx, K_VaArg, va, VA_GPR));
                    if (prec < 0) prec_given = 0;
                    c = g_s8(ctx, ++p);
                } else {
                    while (g_u8(ctx, K_CtypeMap + (u32)(c & 0xFF)) & CTYPE_DIGIT) {
                        prec = prec * 10 + c - '0';
                        c = g_s8(ctx, ++p);
                    }
                }
            }
            /* size modifier */
            int had_size = 1;
            if (c == 'h') {
                argsize = ARG_SHORT;
                if (g_s8(ctx, p + 1) == 'h') { argsize = ARG_CHAR; p++; }
            } else if (c == 'l') {
                argsize = ARG_LONG;
                if (g_s8(ctx, p + 1) == 'l') { argsize = ARG_LLONG; p++; }
            } else if (c == 'L') {
                argsize = ARG_LDOUBLE;
            } else {
                had_size = 0;
            }
            if (had_size) c = g_s8(ctx, ++p);

            /* conversion: defaults and validity */
            conv = (u32)c & 0xFF;
            switch (c) {
            case 'd': case 'i': case 'o': case 'u': case 'x': case 'X':
                if (argsize == ARG_LDOUBLE) conv = CONV_BAD;
                else if (!prec_given) prec = 1;
                else if (justify == JUSTIFY_ZERO) justify = JUSTIFY_RIGHT;   /* a precision cancels '0' */
                break;
            case 'f': case 'F':
                if (argsize == ARG_SHORT || argsize == ARG_LLONG) conv = CONV_BAD;
                else if (!prec_given) prec = 6;
                break;
            case 'a': case 'A':
                if (!prec_given) prec = 13;
                if (argsize == ARG_SHORT || argsize == ARG_LLONG || argsize == ARG_CHAR) conv = CONV_BAD;
                break;
            case 'g': case 'G':
                if (prec == 0) prec = 1;
                /* fall through: the e/E checks */
            case 'e': case 'E':
                if (argsize == ARG_SHORT || argsize == ARG_LLONG || argsize == ARG_CHAR) conv = CONV_BAD;
                else if (!prec_given) prec = 6;
                break;
            case 'p':                           /* %p = %#lx with precision 8 */
                conv = 'x'; alt = 1; argsize = ARG_LONG; prec = 8;
                break;
            case 'c':
                if (argsize == ARG_LONG) argsize = ARG_WIDE;
                else if (prec_given || argsize != ARG_INT) conv = CONV_BAD;
                break;
            case 's':
                if (argsize == ARG_LONG) argsize = ARG_WIDE;
                else if (argsize != ARG_INT) conv = CONV_BAD;
                break;
            case 'n':
                if (argsize == ARG_LDOUBLE) conv = CONV_BAD;
                break;
            default:
                conv = CONV_BAD;
                break;
            }
        }
    }

    /* the record in the frame, then its four words to spec_out */
    g_w8(ctx, rec + SPEC_JUSTIFY, justify);
    g_w8(ctx, rec + SPEC_SIGN, sign);
    g_w8(ctx, rec + SPEC_PREC_GIVEN, prec_given);
    g_w8(ctx, rec + SPEC_ALT, alt);
    g_w8(ctx, rec + SPEC_ARGSIZE, argsize);
    g_w8(ctx, rec + SPEC_CONV, conv);
    g_w32(ctx, rec + SPEC_WIDTH, (u32)width);
    g_w32(ctx, rec + SPEC_PREC, (u32)prec);
    msl3_copy_spec(ctx, out, rec);
    port_frame_leave(ctx, 0x30);
    ctx->gpr[3] = p + 1;
}

/* ======================================================================================================
 * integer converters (write the text BACKWARDS, ending at buf_end - 1 with a NUL)
 * ====================================================================================================== */

/* the digit character of `d` (0..15) for conversion `conv` ('x' lower case, anything else upper case) */
static u32 msl3_digit_char(u32 d, u32 conv) {
    if ((s32)d < 10) return d + '0';
    return conv == 'x' ? d + HEX_LOWER_BASE : d + HEX_UPPER_BASE;
}

/* long2str(value, buf_end, spec) -> address of the first character, or 0 when the text would not fit.
 * Converts a 32-bit argument for d i o u x X: sign / '#' prefixes ("0" for octal, "0x"/"0X" for hex),
 * precision zeros (zero-fill justification turns the width into the precision, less the sign/prefix), and
 * clears spec->sign for the unsigned conversions.  `spec` is the formatter's by-value copy (it is modified).
 * 0x80345DDC (136 instr, leaf). */
void port_pformatter_long2str(CPUState* ctx) {
    u32 value = ctx->gpr[3];
    const u32 buf_end = ctx->gpr[4], spec = ctx->gpr[5];
    u32 p = buf_end - 1;
    int negative = 0;
    s32 digits = 0;
    g_w8(ctx, p, 0);

    /* "%.0d" of 0 prints nothing (except "%#.0o", which prints "0") */
    if (value == 0 && g_u32(ctx, spec + SPEC_PREC) == 0
        && (g_u8(ctx, spec + SPEC_ALT) == 0 || g_u8(ctx, spec + SPEC_CONV) != 'o')) {
        ctx->gpr[3] = p;
        return;
    }

    u32 base = ctx->gpr[0];                     /* other conversions never reach here (the original keeps r0) */
    switch (g_u8(ctx, spec + SPEC_CONV)) {
    case 'd': case 'i':
        base = 10;
        if ((s32)value < 0) { value = 0u - value; negative = 1; }
        break;
    case 'o': base = 8;  g_w8(ctx, spec + SPEC_SIGN, 0); break;
    case 'u': base = 10; g_w8(ctx, spec + SPEC_SIGN, 0); break;
    case 'x': case 'X': base = 16; g_w8(ctx, spec + SPEC_SIGN, 0); break;
    default: break;
    }

    do {
        const u32 q = base ? value / base : 0;  /* divwu by 0 gives 0 in the recompiler */
        const u32 d = value - q * base;
        value = q;
        g_w8(ctx, --p, msl3_digit_char(d, g_u8(ctx, spec + SPEC_CONV)));
        digits++;
    } while (value != 0);

    if (base == 8 && g_u8(ctx, spec + SPEC_ALT) != 0 && g_u8(ctx, p) != '0') {
        g_w8(ctx, --p, '0');
        digits++;
    }
    if (g_u8(ctx, spec + SPEC_JUSTIFY) == JUSTIFY_ZERO) {
        g_w32(ctx, spec + SPEC_PREC, g_u32(ctx, spec + SPEC_WIDTH));
        if (negative || g_u8(ctx, spec + SPEC_SIGN) != 0)
            g_w32(ctx, spec + SPEC_PREC, g_u32(ctx, spec + SPEC_PREC) - 1);
        if (base == 16 && g_u8(ctx, spec + SPEC_ALT) != 0)
            g_w32(ctx, spec + SPEC_PREC, g_u32(ctx, spec + SPEC_PREC) - 2);
    }
    if ((s32)(g_u32(ctx, spec + SPEC_PREC) + (buf_end - p)) > PF_MAX_TEXT) {
        ctx->gpr[3] = 0;
        return;
    }
    while (digits < (s32)g_u32(ctx, spec + SPEC_PREC)) {
        g_w8(ctx, --p, '0');
        digits++;
    }
    if (base == 16 && g_u8(ctx, spec + SPEC_ALT) != 0) {
        g_w8(ctx, p - 1, g_u8(ctx, spec + SPEC_CONV));
        g_w8(ctx, p - 2, '0');
        p -= 2;
    }
    if (negative) g_w8(ctx, --p, '-');
    else if (g_u8(ctx, spec + SPEC_SIGN) == SIGN_PLUS) g_w8(ctx, --p, '+');
    else if (g_u8(ctx, spec + SPEC_SIGN) == SIGN_SPACE) g_w8(ctx, --p, ' ');
    ctx->gpr[3] = p;
}

/* longlong2str(hi, lo, buf_end, spec) -> address of the first character, or 0 when the text would not fit.
 * The 64-bit twin of long2str (%lld %llu %llo %llx); each digit is one __mod2u call (remainder) followed by one
 * __div2u call (quotient), both guest functions called in that order.  0x80345B00 (183 instr). */
void port_pformatter_longlong2str(CPUState* ctx) {
    u32 hi = ctx->gpr[3], lo = ctx->gpr[4];
    const u32 buf_end = ctx->gpr[5], spec = ctx->gpr[6];
    u32 p = buf_end - 1;
    int negative = 0;
    s32 digits = 0;
    g_w8(ctx, p, 0);

    if ((hi | lo) == 0 && g_u32(ctx, spec + SPEC_PREC) == 0
        && (g_u8(ctx, spec + SPEC_ALT) == 0 || g_u8(ctx, spec + SPEC_CONV) != 'o')) {
        ctx->gpr[3] = p;
        return;
    }

    u32 base_hi = ctx->gpr[29], base_lo = ctx->gpr[28];   /* other conversions never reach here (the original keeps r29:r28) */
    switch (g_u8(ctx, spec + SPEC_CONV)) {
    case 'd': case 'i':
        base_lo = 10; base_hi = 0;
        if ((s32)hi < 0) {                      /* 64-bit negate */
            lo = 0u - lo;
            hi = ~hi + (lo == 0 ? 1u : 0u);
            negative = 1;
        }
        break;
    case 'o': base_lo = 8;  g_w8(ctx, spec + SPEC_SIGN, 0); base_hi = 0; break;
    case 'u': base_lo = 10; g_w8(ctx, spec + SPEC_SIGN, 0); base_hi = 0; break;
    case 'x': case 'X': base_lo = 16; g_w8(ctx, spec + SPEC_SIGN, 0); base_hi = 0; break;
    default: break;
    }

    do {
        guest_call(ctx, K_Mod2u, hi, lo, base_hi, base_lo);
        const u32 d = ctx->gpr[4];              /* low word of the remainder */
        hi = guest_call(ctx, K_Div2u, hi, lo, base_hi, base_lo);
        lo = ctx->gpr[4];
        g_w8(ctx, --p, msl3_digit_char(d, g_u8(ctx, spec + SPEC_CONV)));
        digits++;
    } while ((hi | lo) != 0);

    const int octal = (base_lo == 8 && base_hi == 0), hex = (base_lo == 16 && base_hi == 0);
    if (octal && g_u8(ctx, spec + SPEC_ALT) != 0 && g_u8(ctx, p) != '0') {
        g_w8(ctx, --p, '0');
        digits++;
    }
    if (g_u8(ctx, spec + SPEC_JUSTIFY) == JUSTIFY_ZERO) {
        g_w32(ctx, spec + SPEC_PREC, g_u32(ctx, spec + SPEC_WIDTH));
        if (negative || g_u8(ctx, spec + SPEC_SIGN) != 0)
            g_w32(ctx, spec + SPEC_PREC, g_u32(ctx, spec + SPEC_PREC) - 1);
        if (hex && g_u8(ctx, spec + SPEC_ALT) != 0)
            g_w32(ctx, spec + SPEC_PREC, g_u32(ctx, spec + SPEC_PREC) - 2);
    }
    if ((s32)(g_u32(ctx, spec + SPEC_PREC) + (buf_end - p)) > PF_MAX_TEXT) {
        ctx->gpr[3] = 0;
        return;
    }
    while (digits < (s32)g_u32(ctx, spec + SPEC_PREC)) {
        g_w8(ctx, --p, '0');
        digits++;
    }
    if (hex && g_u8(ctx, spec + SPEC_ALT) != 0) {
        g_w8(ctx, p - 1, g_u8(ctx, spec + SPEC_CONV));
        g_w8(ctx, p - 2, '0');
        p -= 2;
    }
    if (negative) g_w8(ctx, --p, '-');
    else if (g_u8(ctx, spec + SPEC_SIGN) == SIGN_PLUS) g_w8(ctx, --p, '+');
    else if (g_u8(ctx, spec + SPEC_SIGN) == SIGN_SPACE) g_w8(ctx, --p, ' ');
    ctx->gpr[3] = p;
}

/* ======================================================================================================
 * floating point: float2str and round_decimal (the digits themselves come from MSL's __num2dec, called as a
 * guest function - nothing here uses the host's printf or float formatting)
 * ====================================================================================================== */

/* MSL's decimal record: +0 sign (s8, nonzero = negative), +2 exponent (s16, of the first digit),
 * +4 digit count (u8), +5 the digits as ASCII ('0'..'9'; "I" = infinity, "N" = NaN).
 * The decform record: +0 style (byte), +2 digits (s16). */
enum { DEC_SIGN = 0, DEC_EXP = 2, DEC_LEN = 4, DEC_TEXT = 5 };
enum { DECFORM_STYLE = 0, DECFORM_DIGITS = 2 };

static const u32 K_Num2Dec      = 0x80342090u;  /* __num2dec(decform*, decimal*), value in f1 */
static const u32 K_RoundDecimal = 0x8034569Cu;  /* round_decimal(decimal*, digits) */
static const u32 K_Strcpy       = SDK_strcpy;
static const u32 K_InfNanText   = G_NULL_STRING;  /* "\0-INF\0-inf\0INF\0inf\0-NAN\0-nan\0NAN\0nan" */
static const u32 K_FloatZero    = GUEST_R2 - 0x2928u;      /* the double 0.0 float2str compares an infinity with */

/* round_decimal(dec, digits): rounds the decimal record to `digits` significant digits, half to even (a dropped
 * "5" followed only by zeros rounds up only after an odd digit), drops the trailing zeros the rounding leaves,
 * and turns a carry out of the first digit into "1" with exponent + 1.  digits < 0, or everything rounding away,
 * gives "0" with exponent 0.  Nothing happens when the record has no more than `digits` digits.
 * 0x8034569C (75 instr, leaf). */
void port_pformatter_round_decimal(CPUState* ctx) {
    const u32 dec = ctx->gpr[3];
    s32 digits = (s32)ctx->gpr[4];
    const u32 text = dec + DEC_TEXT;
    int to_zero = 0;

    if (digits < 0) {
        to_zero = 1;
    } else {
        const s32 len = (s32)g_u8(ctx, dec + DEC_LEN);
        if (digits >= len) return;
        u32 p = text + (u32)digits;             /* the first digit dropped */
        const s32 dropped = (s8)(g_u8(ctx, p) - '0');
        u32 carry;
        if (dropped == 5) {
            /* exactly half? look for a nonzero digit after the 5 */
            u32 q = text + (u32)len;
            do { q--; } while (q > p && g_u8(ctx, q) == '0');
            carry = (q == p) ? (g_u8(ctx, p - 1) & 1) : 1;
        } else {
            carry = dropped > 5;
        }
        /* add the carry from the last kept digit backwards; a digit that ends up 0 is dropped as trailing */
        for (; digits != 0; digits--) {
            const s32 d = (s8)(g_u8(ctx, --p) + carry - '0');
            carry = d > 9;
            if (!carry && d != 0) {
                g_w8(ctx, p, (u32)d + '0');
                break;
            }
        }
        if (carry) {
            g_w16(ctx, dec + DEC_EXP, g_u16(ctx, dec + DEC_EXP) + 1);
            g_w8(ctx, dec + DEC_LEN, 1);
            g_w8(ctx, text, '1');
            return;
        }
        if (digits == 0) to_zero = 1;
        else g_w8(ctx, dec + DEC_LEN, (u32)digits);
    }
    if (to_zero) {
        g_w16(ctx, dec + DEC_EXP, 0);
        g_w8(ctx, dec + DEC_LEN, 1);
        g_w8(ctx, text, '0');
    }
}

/* the sign character float2str puts in front of a finite number */
static u32 msl3_put_sign(CPUState* ctx, u32 p, u32 dec, u32 spec) {
    if (g_s8(ctx, dec + DEC_SIGN) != 0) g_w8(ctx, --p, '-');
    else if (g_u8(ctx, spec + SPEC_SIGN) == SIGN_PLUS) g_w8(ctx, --p, '+');
    else if (g_u8(ctx, spec + SPEC_SIGN) == SIGN_SPACE) g_w8(ctx, --p, ' ');
    return p;
}

/* float2str(value = f1, buf_end, spec) -> address of the first character, or 0 when the text would not fit.
 * %e %E %f %F %g %G of a double: __num2dec gives up to 32 significant digits (decform style 0, 32 digits), the
 * trailing zeros are dropped, round_decimal cuts to the precision, and the text is written backwards from
 * buf_end - 1 (NUL there).  %g picks %e when the exponent is < -4 or >= the precision, and without '#' the
 * precision becomes the digits left (so trailing zeros never print).  Infinity / NaN print "inf" "-inf" "nan"
 * "-nan" (upper case for an upper-case conversion) with strcpy.  `spec` is the formatter's copy (modified).
 * 0x80344FB0 (443 instr), frame 0x50. */
void port_strtod_special(CPUState* ctx) {
    const f64 value = ctx->fpr[1];
    const u32 buf_end = ctx->gpr[3], spec = ctx->gpr[4];
    if ((s32)g_u32(ctx, spec + SPEC_PREC) > PF_MAX_TEXT) { ctx->gpr[3] = 0; return; }

    const u32 sp = port_frame_enter(ctx, 0x50);
    const u32 form = sp + 8, dec = sp + 0xC, text = dec + DEC_TEXT;
    u32 result;

    g_w8(ctx, form + DECFORM_STYLE, 0);
    g_w16(ctx, form + DECFORM_DIGITS, FLOAT_DIGITS_MAX);
    guest_call(ctx, K_Num2Dec, form, dec);      /* f1 still holds the value */

    /* drop trailing zeros (keep at least one digit) */
    {
        u32 q = text + g_u8(ctx, dec + DEC_LEN);
        while (g_u8(ctx, dec + DEC_LEN) > 1 && g_u8(ctx, --q) == '0') {
            g_w8(ctx, dec + DEC_LEN, g_u8(ctx, dec + DEC_LEN) - 1);
            g_w16(ctx, dec + DEC_EXP, g_u16(ctx, dec + DEC_EXP) + 1);
        }
    }

    const int upper = (g_u8(ctx, K_CtypeMap + g_u8(ctx, spec + SPEC_CONV)) & CTYPE_UPPER) != 0;
    const u32 first = g_u8(ctx, text);
    if (first == 'I') {
        u32 p;
        if (value < msl3_rd64(ctx, K_FloatZero)) { p = buf_end - 5; guest_call(ctx, K_Strcpy, p, K_InfNanText + (upper ? 1 : 6)); }
        else                                     { p = buf_end - 4; guest_call(ctx, K_Strcpy, p, K_InfNanText + (upper ? 0xB : 0xF)); }
        result = p;
        goto done;
    }
    if (first == 'N') {
        u32 p;
        if (g_s8(ctx, dec + DEC_SIGN) != 0) { p = buf_end - 5; guest_call(ctx, K_Strcpy, p, K_InfNanText + (upper ? 0x13 : 0x18)); }
        else                                { p = buf_end - 4; guest_call(ctx, K_Strcpy, p, K_InfNanText + (upper ? 0x1D : 0x21)); }
        result = p;
        goto done;
    }
    if (first == '0') g_w16(ctx, dec + DEC_EXP, 0);

    /* exponent of the first digit -> exponent of the number */
    g_w16(ctx, dec + DEC_EXP, g_u16(ctx, dec + DEC_EXP) + g_u8(ctx, dec + DEC_LEN) - 1);
    u32 p = buf_end - 1;
    g_w8(ctx, p, 0);

    enum { STYLE_NONE, STYLE_E, STYLE_F } style;
    switch (g_u8(ctx, spec + SPEC_CONV)) {
    case 'e': case 'E': style = STYLE_E; break;
    case 'f': case 'F': style = STYLE_F; break;
    case 'g': case 'G': {
        if ((s32)g_u8(ctx, dec + DEC_LEN) > (s32)g_u32(ctx, spec + SPEC_PREC))
            guest_call(ctx, K_RoundDecimal, dec, g_u32(ctx, spec + SPEC_PREC));
        const s32 exp = g_s16(ctx, dec + DEC_EXP);
        const s32 prec = (s32)g_u32(ctx, spec + SPEC_PREC);
        if (exp < -4 || exp >= prec) {
            if (g_u8(ctx, spec + SPEC_ALT) != 0) g_w32(ctx, spec + SPEC_PREC, (u32)(prec - 1));
            else g_w32(ctx, spec + SPEC_PREC, g_u8(ctx, dec + DEC_LEN) - 1);
            g_w8(ctx, spec + SPEC_CONV, g_u8(ctx, spec + SPEC_CONV) == 'g' ? 'e' : 'E');
            style = STYLE_E;
        } else {
            if (g_u8(ctx, spec + SPEC_ALT) != 0) {
                g_w32(ctx, spec + SPEC_PREC, (u32)(prec - (exp + 1)));
            } else {
                const s32 frac = (s32)g_u8(ctx, dec + DEC_LEN) - (exp + 1);
                g_w32(ctx, spec + SPEC_PREC, (u32)frac);
                if (frac < 0) g_w32(ctx, spec + SPEC_PREC, 0);
            }
            style = STYLE_F;
        }
        break;
    }
    default: style = STYLE_NONE; break;         /* not a float conversion: the empty string */
    }

    if (style == STYLE_E) {
        /* d.ddde+XX: written backwards - exponent digits (at least 2), its sign, the 'e'/'E', the digits */
        if ((s32)g_u8(ctx, dec + DEC_LEN) > (s32)g_u32(ctx, spec + SPEC_PREC) + 1)
            guest_call(ctx, K_RoundDecimal, dec, g_u32(ctx, spec + SPEC_PREC) + 1);
        s32 e = g_s16(ctx, dec + DEC_EXP);
        u32 exp_sign = '+';
        if (e < 0) { e = -e; exp_sign = '-'; }
        for (s32 n = 0; e != 0 || n < 2; n++) {
            g_w8(ctx, --p, (u32)(e % 10) + '0');
            e /= 10;
        }
        g_w8(ctx, p - 1, exp_sign);
        g_w8(ctx, p - 2, g_u8(ctx, spec + SPEC_CONV));
        p -= 2;
        if ((s32)(g_u32(ctx, spec + SPEC_PREC) + (buf_end - p)) > PF_MAX_TEXT) { result = 0; goto done; }
        const s32 len = (s32)g_u8(ctx, dec + DEC_LEN);
        const s32 prec = (s32)g_u32(ctx, spec + SPEC_PREC);
        if (len < prec + 1) {
            for (u32 k = (u32)(prec + 2 - len); --k != 0; ) g_w8(ctx, --p, '0');
        }
        /* the digits after the first (len - 1 of them; the count is unsigned as in the original) */
        u32 src = text + (u32)len;
        for (u32 k = (u32)len; --k != 0; ) g_w8(ctx, --p, g_u8(ctx, --src));
        if (g_u32(ctx, spec + SPEC_PREC) != 0 || g_u8(ctx, spec + SPEC_ALT) != 0) g_w8(ctx, --p, '.');
        g_w8(ctx, --p, g_u8(ctx, text));
        result = msl3_put_sign(ctx, p, dec, spec);
    } else if (style == STYLE_F) {
        /* ddd.fff: fraction digits available, rounded to the precision, then written backwards */
        s32 frac = g_s16(ctx, dec + DEC_EXP);
        frac = (s32)g_u8(ctx, dec + DEC_LEN) - frac - 1;
        if (frac < 0) frac = 0;
        const s32 prec0 = (s32)g_u32(ctx, spec + SPEC_PREC);
        if (frac > prec0) {
            guest_call(ctx, K_RoundDecimal, dec, g_u8(ctx, dec + DEC_LEN) - (u32)(frac - prec0));
            frac = (s32)g_u8(ctx, dec + DEC_LEN) - g_s16(ctx, dec + DEC_EXP) - 1;
            if (frac < 0) frac = 0;
        }
        s32 whole = g_s16(ctx, dec + DEC_EXP) + 1;
        if (whole < 0) whole = 0;
        if (whole + frac > PF_MAX_TEXT) { result = 0; goto done; }

        u32 src = text + g_u8(ctx, dec + DEC_LEN);
        /* zeros beyond the available fraction digits, up to the precision */
        for (s32 k = 0; k < (s32)g_u32(ctx, spec + SPEC_PREC) - frac; k++) g_w8(ctx, --p, '0');
        /* the fraction digits the record has, then zeros for the leading fraction positions it does not */
        s32 k = 0;
        for (; k < frac && k < (s32)g_u8(ctx, dec + DEC_LEN); k++) g_w8(ctx, --p, g_u8(ctx, --src));
        for (; k < frac; k++) g_w8(ctx, --p, '0');
        if (g_u32(ctx, spec + SPEC_PREC) != 0 || g_u8(ctx, spec + SPEC_ALT) != 0) g_w8(ctx, --p, '.');
        if (whole != 0) {
            /* zeros for the integer positions past the digits, then the remaining digits */
            s32 j = 0;
            for (; j < whole - (s32)g_u8(ctx, dec + DEC_LEN); j++) g_w8(ctx, --p, '0');
            for (; j < whole; j++) g_w8(ctx, --p, g_u8(ctx, --src));
        } else {
            g_w8(ctx, --p, '0');
        }
        result = msl3_put_sign(ctx, p, dec, spec);
    } else {
        result = p;
    }

done:
    port_frame_leave(ctx, 0x50);
    ctx->gpr[3] = result;
}

/* ======================================================================================================
 * __pformatter
 * ====================================================================================================== */

/* __pformatter's frame (0x2C0) */
enum {
    PF_PAD_CHAR    = 0x08,  /* the ' ' written for left-justified padding */
    PF_FILL_CHAR   = 0x09,  /* ' ' or '0' for right-justified padding (set to ' ' on entry) */
    PF_SPEC_A      = 0x0C,  /* spec copy for double2hex */
    PF_SPEC_F      = 0x1C,  /* spec copy for float2str */
    PF_SPEC_UL     = 0x2C,  /* spec copy for long2str, unsigned */
    PF_SPEC_ULL    = 0x3C,  /* spec copy for longlong2str, unsigned */
    PF_SPEC_SL     = 0x4C,  /* spec copy for long2str, signed */
    PF_SPEC_SLL    = 0x5C,  /* spec copy for longlong2str, signed */
    PF_SPEC        = 0x6C,  /* the spec record parse_format fills */
    PF_BUF         = 0x7C,  /* conversion buffer (%c, %%, %ls) */
    PF_TEXT_LAST   = 0x27B, /* the converters' NUL: text length = this - text start */
    PF_BUF_END     = 0x27C
};

/* one call of the output procedure; 0 = it failed */
static int msl3_emit(CPUState* ctx, u32 proc, u32 proc_arg, u32 src, u32 len) {
    ctx->gpr[12] = proc;                        /* the original calls through r12 / ctr */
    return guest_call(ctx, proc, proc_arg, src, len) != 0;
}

/* the body of __pformatter, on its frame at sp; returns the character count or -1 */
static s32 msl3_pformatter(CPUState* ctx, u32 sp, u32 proc, u32 proc_arg, u32 fmt, u32 va) {
    const u32 spec = sp + PF_SPEC, buf_end = sp + PF_BUF_END, cbuf = sp + PF_BUF;
    u32 total = 0;
    g_w8(ctx, sp + PF_FILL_CHAR, ' ');

    while (g_s8(ctx, fmt) != 0) {
        /* the literal text up to the next '%' */
        const u32 percent = guest_call(ctx, K_Strchr, fmt, '%');
        if (percent == 0) {
            const u32 len = guest_call(ctx, K_Strlen, fmt);
            total += len;
            if (len != 0 && !msl3_emit(ctx, proc, proc_arg, fmt, len)) return -1;
            return (s32)total;
        }
        const u32 lit = percent - fmt;
        total += lit;
        if (lit != 0 && !msl3_emit(ctx, proc, proc_arg, fmt, lit)) return -1;

        fmt = guest_call(ctx, K_ParseFormat, percent, va, spec);

        u32 text = 0;                           /* the converted text */
        u32 len = 0;                            /* its length */
        int bad = 0;                            /* print the rest of the format verbatim and stop */
        const u32 conv = g_u8(ctx, spec + SPEC_CONV);
        switch (conv) {
        case 'd': case 'i':
        case 'o': case 'u': case 'x': case 'X': {
            const int is_signed = (conv == 'd' || conv == 'i');
            u32 v = 0, hi = 0, lo = 0;
            const u32 size = g_u8(ctx, spec + SPEC_ARGSIZE);
            if (size == ARG_LLONG) {
                const u32 a = guest_call(ctx, K_VaArg, va, VA_GPR_PAIR);
                hi = g_u32(ctx, a); lo = g_u32(ctx, a + 4);
            } else {
                v = g_u32(ctx, guest_call(ctx, K_VaArg, va, VA_GPR));
            }
            const u32 size2 = g_u8(ctx, spec + SPEC_ARGSIZE);
            if (size2 == ARG_SHORT) v = is_signed ? (u32)(s32)(s16)v : (v & 0xFFFF);
            if (size2 == ARG_CHAR)  v = is_signed ? (u32)(s32)(s8)v : (v & 0xFF);
            if (size2 == ARG_LLONG) {
                const u32 copy = sp + (is_signed ? PF_SPEC_SLL : PF_SPEC_ULL);
                msl3_copy_spec(ctx, copy, spec);
                text = guest_call(ctx, K_LongLong2Str, hi, lo, buf_end, copy);
            } else {
                const u32 copy = sp + (is_signed ? PF_SPEC_SL : PF_SPEC_UL);
                msl3_copy_spec(ctx, copy, spec);
                text = guest_call(ctx, K_Long2Str, v, buf_end, copy);
            }
            if (text == 0) bad = 1;
            else len = sp + PF_TEXT_LAST - text;
            break;
        }
        case 'e': case 'f': case 'g': case 'E': case 'F': case 'G':
        case 'a': case 'A': {
            /* long double is a double here: both argument sizes read one fpr slot */
            const u32 a = guest_call(ctx, K_VaArg, va, VA_FPR);
            const f64 value = msl3_rd64(ctx, a);
            const int hexfloat = (conv == 'a' || conv == 'A');
            const u32 copy = sp + (hexfloat ? PF_SPEC_A : PF_SPEC_F);
            msl3_copy_spec(ctx, copy, spec);
            ctx->fpr[1] = value;                /* lfd: ps1 is left as it was */
            text = guest_call(ctx, hexfloat ? K_Double2Hex : K_Float2Str, buf_end, copy);
            if (text == 0) bad = 1;
            else len = sp + PF_TEXT_LAST - text;
            break;
        }
        case 's': {
            if (g_u8(ctx, spec + SPEC_ARGSIZE) == ARG_WIDE) {
                u32 ws = g_u32(ctx, guest_call(ctx, K_VaArg, va, VA_GPR));
                if (ws == 0) ws = K_NullWString;
                if ((s32)guest_call(ctx, K_Wcstombs, cbuf, ws, WCSTOMBS_MAX) < 0) { bad = 1; break; }
                text = cbuf;
            } else {
                text = g_u32(ctx, guest_call(ctx, K_VaArg, va, VA_GPR));
            }
            if (text == 0) text = K_NullString;
            if (g_u8(ctx, spec + SPEC_ALT) != 0) {
                /* "%#s": a Pascal string, length byte first */
                len = g_u8(ctx, text);
                text++;
                if (g_u8(ctx, spec + SPEC_PREC_GIVEN) != 0 && (s32)len > (s32)g_u32(ctx, spec + SPEC_PREC))
                    len = g_u32(ctx, spec + SPEC_PREC);
            } else if (g_u8(ctx, spec + SPEC_PREC_GIVEN) != 0) {
                len = g_u32(ctx, spec + SPEC_PREC);
                const u32 nul = guest_call(ctx, K_Memchr, text, 0, len);
                if (nul != 0) len = nul - text;
            } else {
                len = guest_call(ctx, K_Strlen, text);
            }
            break;
        }
        case 'n': {
            /* store the count so far; nothing is printed */
            const u32 a = guest_call(ctx, K_VaArg, va, VA_GPR);
            const u32 size = g_u8(ctx, spec + SPEC_ARGSIZE);
            const u32 dst = g_u32(ctx, a);
            switch (size) {
            case ARG_INT:   g_w32(ctx, dst, total); break;
            case ARG_SHORT: g_w16(ctx, dst, total); break;
            case ARG_LONG:  g_w32(ctx, dst, total); break;
            case ARG_LLONG: g_w32(ctx, dst + 4, total); g_w32(ctx, dst, (u32)((s32)total >> 31)); break;
            default: break;                     /* %hhn and the others store nothing */
            }
            continue;
        }
        case 'c': {
            text = cbuf;
            const u32 ch = g_u32(ctx, guest_call(ctx, K_VaArg, va, VA_GPR));
            len = 1;
            g_w8(ctx, cbuf, ch);
            break;
        }
        case '%':
            g_w8(ctx, cbuf, '%');
            text = cbuf;
            len = 1;
            break;
        default:
            bad = 1;
            break;
        }

        if (bad) {
            /* an invalid directive: everything from its '%' on is printed as it is, and formatting ends */
            const u32 rest = guest_call(ctx, K_Strlen, percent);
            total += rest;
            if (rest != 0 && !msl3_emit(ctx, proc, proc_arg, percent, rest)) return -1;
            return (s32)total;
        }

        /* padding to the field width */
        u32 printed = len;
        if (g_u8(ctx, spec + SPEC_JUSTIFY) != JUSTIFY_LEFT) {
            g_w8(ctx, sp + PF_FILL_CHAR, g_u8(ctx, spec + SPEC_JUSTIFY) == JUSTIFY_ZERO ? '0' : ' ');
            const s32 first = g_s8(ctx, text);
            if ((first == '+' || first == '-' || first == ' ') && g_u8(ctx, sp + PF_FILL_CHAR) == '0') {
                /* zero fill goes after the sign */
                if (!msl3_emit(ctx, proc, proc_arg, text, 1)) return -1;
                text++;
                len--;
            }
            while ((s32)printed < (s32)g_u32(ctx, spec + SPEC_WIDTH)) {
                if (!msl3_emit(ctx, proc, proc_arg, sp + PF_FILL_CHAR, 1)) return -1;
                printed++;
            }
        }
        if (len != 0 && !msl3_emit(ctx, proc, proc_arg, text, len)) return -1;
        if (g_u8(ctx, spec + SPEC_JUSTIFY) == JUSTIFY_LEFT) {
            while ((s32)printed < (s32)g_u32(ctx, spec + SPEC_WIDTH)) {
                g_w8(ctx, sp + PF_PAD_CHAR, ' ');
                if (!msl3_emit(ctx, proc, proc_arg, sp + PF_PAD_CHAR, 1)) return -1;
                printed++;
            }
        }
        total += printed;
    }
    return (s32)total;
}

/* __pformatter(proc, proc_arg, format, va_list) -> number of characters produced, or -1 when the output
 * procedure failed.  MSL's printf engine: copies the literal text of `format` and each converted directive to
 * proc(proc_arg, src, len) (a guest function: called with exactly the original sequence of chunks, one call per
 * padding character).  An invalid directive prints the rest of the format verbatim and ends formatting.
 * 0x8034483C (477 instr), frame 0x2C0.  (ApplyPsoNames: "strtod" - a misname.) */
void port_strtod(CPUState* ctx) {
    const u32 proc = ctx->gpr[3], proc_arg = ctx->gpr[4], fmt = ctx->gpr[5], va = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x2C0);
    const s32 result = msl3_pformatter(ctx, sp, proc, proc_arg, fmt, va);
    port_frame_leave(ctx, 0x2C0);
    ctx->gpr[3] = (u32)result;
}

/* ======================================================================================================
 * sprintf / snprintf
 * ====================================================================================================== */

/* sprintf's and snprintf's frame (0xA0): the va_list register save area and the records they pass */
enum {
    SP_SAVE_GPR = 0x08,     /* r3..r10 */
    SP_SAVE_FPR = 0x28,     /* f1..f8 (only when the caller set cr1.eq = float arguments in registers) */
    SP_OUTSTR   = 0x68,     /* OutStr {buf, max, count} for __StringWrite */
    SP_VA_LIST  = 0x74,     /* va_list {gpr count, fpr count, overflow area, save area} */
    SP_FRAME    = 0xA0,
    SP_OVERFLOW = 0xA8      /* the caller's parameter area: the 9th+ arguments */
};

/* the va_start part of both prologues: spill r3..r10 (and f1..f8 when cr1.eq is set) and build the va_list
 * with `named` integer arguments already used */
static void msl3_va_start(CPUState* ctx, u32 sp, u32 named) {
    if (ctx->cr & (1u << 25)) {                 /* cr1.eq (bit 6): the caller passes floats in registers */
        for (u32 k = 0; k < 8; k++) msl3_wd64(ctx, sp + SP_SAVE_FPR + 8 * k, ctx->fpr[1 + k]);
    }
    for (u32 k = 0; k < 8; k++) g_w32(ctx, sp + SP_SAVE_GPR + 4 * k, ctx->gpr[3 + k]);
    g_w32(ctx, sp + SP_VA_LIST + 0, named << 24);       /* gpr count = named, fpr count = 0 */
    g_w32(ctx, sp + SP_VA_LIST + VA_OVERFLOW, sp + SP_OVERFLOW);
    g_w32(ctx, sp + SP_VA_LIST + VA_REG_SAVE, sp + SP_SAVE_GPR);
}

/* sprintf(dst, format, ...) -> the length __pformatter returns.  Formats into dst through __StringWrite with no
 * size limit, then writes the NUL at dst[length] (at dst[-2] when formatting failed with -1; nothing when dst
 * is 0).  0x803444D0 (56 instr), frame 0xA0. */
void port_sprintf(CPUState* ctx) {
    const u32 dst = ctx->gpr[3], fmt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, SP_FRAME);
    msl3_va_start(ctx, sp, 2);
    g_w32(ctx, sp + SP_OUTSTR + OUTSTR_BUF, dst);
    g_w32(ctx, sp + SP_OUTSTR + OUTSTR_MAX, 0xFFFFFFFFu);
    g_w32(ctx, sp + SP_OUTSTR + OUTSTR_COUNT, 0);
    const u32 n = guest_call(ctx, K_PFormatter, K_StringWrite, sp + SP_OUTSTR, fmt, sp + SP_VA_LIST);
    if (dst != 0) g_w8(ctx, dst + (n == 0xFFFFFFFFu ? (u32)-2 : n), 0);
    port_frame_leave(ctx, SP_FRAME);
    ctx->gpr[3] = n;
}

/* snprintf(dst, size, format, ...) -> the length __pformatter returns (the full length, even when truncated).
 * At most `size` bytes go to dst through __StringWrite; the NUL is written at dst[min(length, size - 1)]
 * (unsigned: a -1 result also lands at size - 1, and size 0 writes it at dst[-1], as the original; nothing when
 * dst is 0).  0x803445B0 (53 instr), frame 0xA0. */
void port_snprintf(CPUState* ctx) {
    const u32 dst = ctx->gpr[3], size = ctx->gpr[4], fmt = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, SP_FRAME);
    msl3_va_start(ctx, sp, 3);
    g_w32(ctx, sp + SP_OUTSTR + OUTSTR_BUF, dst);
    g_w32(ctx, sp + SP_OUTSTR + OUTSTR_MAX, size);
    g_w32(ctx, sp + SP_OUTSTR + OUTSTR_COUNT, 0);
    const u32 n = guest_call(ctx, K_PFormatter, K_StringWrite, sp + SP_OUTSTR, fmt, sp + SP_VA_LIST);
    if (dst != 0) g_w8(ctx, dst + (n < size ? n : size - 1), 0);
    port_frame_leave(ctx, SP_FRAME);
    ctx->gpr[3] = n;
}
