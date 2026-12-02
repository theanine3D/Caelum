/* l6e - logic batch 6, part e (2026-11-22): vendor / library leaves and small helpers as readable C.
 *
 *   0x80348FB8 MSL __strtoul (the scanner behind strtol / strtoul / sscanf %d)
 *   0x803845C8 modff with a static integer-part slot
 *   0x8038D970 / 0x8038D9A0 / 0x8038D9A8  a 64-tick clock: now, difference, to microseconds
 *   0x8039A1F4 / 0x8039C1E4  ASK IME library: reset an input context, free a chain of nodes
 *   0x803A43E4 / 0x803A4408 / 0x803A502C  AVE-TCP: stack state get/set, read the current interface's link byte
 *
 * Guest memory goes through the generic mem_readN / mem_writeN accessors (SDK_PORT_RULES 1): these are library
 * functions that may be handed any address.  Every function leaves r3 (and f1 where it touches it) exactly as the
 * original does; functions with a frame mirror its saved words, LR and the callee-saved registers held across calls.
 */
#include "port.h"
#include <string.h>

static inline u32 read_u8(CPUState* c, u32 a) { return mem_read8(c, a); }
static inline u32 read_u32(CPUState* c, u32 a) { return mem_read32(c, a); }
static inline s32 rds16(CPUState* c, u32 a) { return (s16)mem_read16(c, a); }
static inline void write_u8(CPUState* c, u32 a, u32 v) { mem_write8(c, a, (u8)v); }
static inline void write_u32(CPUState* c, u32 a, u32 v) { mem_write32(c, a, v); }

static inline u32 f32_bits(f32 v) { u32 b; memcpy(&b, &v, 4); return b; }
static inline f32 f32_from(u32 b) { f32 v; memcpy(&v, &b, 4); return v; }
static inline u64 f64_bits(f64 v) { u64 b; memcpy(&b, &v, 8); return b; }
static inline f64 f64_from(u64 b) { f64 v; memcpy(&v, &b, 8); return v; }

/* ======================================================================================================
 * MSL __strtoul
 * ====================================================================================================== */

static const u32 K_CTYPE_MAP = G_CTYPE_MAP;   /* MSL __ctype_map: 256 flag bytes */
static const u32 K_UPPER_MAP = G_NJ_CHAR_MAP;   /* MSL __upper_map: 256 bytes, toupper */
enum { CT_SPACE = 0x06, CT_DIGIT = 0x10, CT_ALPHA = 0xC0 };   /* motion|space, digit, lower|upper */

/* the scanner's states (r25); the loop runs while none of FINISHED / FAILURE is set */
enum { ST_START = 0x01, ST_CHECK_ZERO = 0x02, ST_LEADING_ZERO = 0x04, ST_NEED_DIGIT = 0x08, ST_DIGIT_LOOP = 0x10,
       ST_FINISHED = 0x20, ST_FAILURE = 0x40 };

/* stack slots shared by the framed functions below: the saved callee-saved registers */
enum { STK_SAVED_R30 = 0x10, STK_SAVED_R31 = 0x14 };
enum { STK_SAVED_GPRS = 0x10 };   /* __strtoul: r20..r31 saved as consecutive words from here */

typedef struct {
    u32 base, max_width, proc, arg, chars_scanned, negative, overflow;   /* r29 r22 r30 r28 r20 r21 r24 */
    u32 state, count, spaces, value, cutoff;                             /* r25 r31 r23 r27 r26 */
} StrtoulState;

/* the callee-saved registers as the original holds them while a callee runs */
static void strtoul_sync(CPUState* ctx, const StrtoulState* s) {
    ctx->gpr[20] = s->chars_scanned; ctx->gpr[21] = s->negative; ctx->gpr[22] = s->max_width;
    ctx->gpr[23] = s->spaces; ctx->gpr[24] = s->overflow; ctx->gpr[25] = s->state;
    ctx->gpr[26] = s->cutoff; ctx->gpr[27] = s->value; ctx->gpr[28] = s->arg;
    ctx->gpr[29] = s->base; ctx->gpr[30] = s->proc; ctx->gpr[31] = s->count;
}

/* ReadProc(arg, c, action): action 0 reads the next character (-1 at the end), 1 puts c back.
 * An indirect call (mtctr r12; bctrl); `ret` is the address after the bctrl. */
static u32 strtoul_proc(CPUState* ctx, const StrtoulState* s, u32 c, u32 action, u32 ret) {
    strtoul_sync(ctx, s);
    ctx->gpr[12] = s->proc;
    ctx->ctr = s->proc;
    const u32 r = guest_call(ctx, s->proc, s->arg, c, action);
    ctx->lr = ret;
    return r;
}

/** __strtoul(base, max_width, ReadProc, ReadProcArg, &chars_scanned, &negative, &overflow) -> the unsigned value.
 * Reads characters through ReadProc (at most max_width counted ones): leading white space, an optional sign (sets
 * *negative), a "0" / "0x" prefix (base 0 picks 8 / 16 / 10), then digits of the base.  *overflow is set when the value
 * passes 0xFFFFFFFF.  *chars_scanned = characters taken (white space included) or 0 when no number was found (the value
 * is then 0).  The last character read is handed back to ReadProc (action 1).  An invalid base (1, < 0, > 36) or
 * max_width < 1 fails at once and hands back the incoming r4 (= max_width) as the "character".
 * Original 0x80348FB8 (222 instr, 0x40-byte frame, r20-r31 saved). */
void port_strtol_impl(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    u32 save[12];
    for (u32 r = 20; r <= 31; r++) save[r - 20] = ctx->gpr[r];
    const u32 sp = port_frame_enter(ctx, 0x40);
    for (u32 r = 20; r <= 31; r++) write_u32(ctx, sp + STK_SAVED_GPRS + 4 * (r - 20), ctx->gpr[r]);   /* prologue: stmw r20 */

    StrtoulState s;
    s.base = ctx->gpr[3]; s.max_width = ctx->gpr[4]; s.proc = ctx->gpr[5]; s.arg = ctx->gpr[6];
    s.chars_scanned = ctx->gpr[7]; s.negative = ctx->gpr[8]; s.overflow = ctx->gpr[9];
    s.state = ST_START; s.count = 0; s.spaces = 0; s.value = 0; s.cutoff = 0;
    write_u32(ctx, s.overflow, 0);
    write_u32(ctx, s.negative, 0);

    u32 c;
    if ((s32)s.base < 0 || s.base == 1 || (s32)s.base > 36 || (s32)s.max_width < 1) {
        s.state = ST_FAILURE;
        c = ctx->gpr[4];                                   /* never read: r4 still holds max_width */
    } else {
        s.count = 1;
        c = strtoul_proc(ctx, &s, 0, 0, 0x80349044u);
    }
    if (s.base != 0) s.cutoff = 0xFFFFFFFFu / s.base;

    while ((s32)s.count <= (s32)s.max_width && c != 0xFFFFFFFFu && (s.state & (ST_FINISHED | ST_FAILURE)) == 0) {
        switch (s.state) {
        case ST_START:
            if (read_u8(ctx, K_CTYPE_MAP + (c & 0xFF)) & CT_SPACE) {          /* skip white space (not counted) */
                c = strtoul_proc(ctx, &s, 0, 0, 0x803490ACu);
                s.spaces++;
                break;
            }
            if (c == '+') {
                s.count++;
                c = strtoul_proc(ctx, &s, 0, 0, 0x803490DCu);
            } else if (c == '-') {
                s.count++;
                c = strtoul_proc(ctx, &s, 0, 0, 0x80349108u);
                write_u32(ctx, s.negative, 1);
            }
            s.state = ST_CHECK_ZERO;
            break;
        case ST_CHECK_ZERO:
            if ((s.base == 0 || s.base == 16) && c == '0') {
                s.state = ST_LEADING_ZERO;
                s.count++;
                c = strtoul_proc(ctx, &s, 0, 0, 0x80349154u);
            } else {
                s.state = ST_NEED_DIGIT;
            }
            break;
        case ST_LEADING_ZERO:
            if (c == 'X' || c == 'x') {
                s.base = 16;
                s.state = ST_NEED_DIGIT;
                s.count++;
                c = strtoul_proc(ctx, &s, 0, 0, 0x80349198u);
            } else {
                if (s.base == 0) s.base = 8;
                s.state = ST_DIGIT_LOOP;
            }
            break;
        case ST_NEED_DIGIT:
        case ST_DIGIT_LOOP: {
            if (s.base == 0) s.base = 10;
            if (s.cutoff == 0) s.cutoff = 0xFFFFFFFFu / s.base;
            const u32 flags = read_u8(ctx, K_CTYPE_MAP + (c & 0xFF));
            u32 digit;
            int ok;
            if (flags & CT_DIGIT) {
                digit = c - '0';
                ok = (s32)digit < (s32)s.base;
            } else if (flags & CT_ALPHA) {
                const u32 up = c == 0xFFFFFFFFu ? 0xFFFFFFFFu : read_u8(ctx, K_UPPER_MAP + (c & 0xFF));
                ok = (s32)(up - 0x37) < (s32)s.base;           /* 'A' - 10 */
                if (ok) {
                    const u32 up2 = c == 0xFFFFFFFFu ? 0xFFFFFFFFu : read_u8(ctx, K_UPPER_MAP + (c & 0xFF));
                    digit = up2 - 0x37;
                }
            } else {
                ok = 0;
            }
            if (!ok) {                                         /* not a digit of this base: the number ends here */
                s.state = s.state == ST_DIGIT_LOOP ? ST_FINISHED : ST_FAILURE;
                break;
            }
            if (s.value > s.cutoff) write_u32(ctx, s.overflow, 1);
            s.value *= s.base;
            if (digit > ~s.value) write_u32(ctx, s.overflow, 1);
            s.value += digit;
            s.state = ST_DIGIT_LOOP;
            s.count++;
            c = strtoul_proc(ctx, &s, 0, 0, 0x803492C4u);
            break;
        }
        default:                                               /* (unreachable) the jump table loops back */
            break;
        }
    }

    if ((s.state & (ST_LEADING_ZERO | ST_DIGIT_LOOP | ST_FINISHED)) == 0) {
        s.value = 0;
        write_u32(ctx, s.chars_scanned, 0);
    } else {
        write_u32(ctx, s.chars_scanned, s.count + s.spaces - 1);
    }
    strtoul_proc(ctx, &s, c, 1, 0x80349318u);                 /* put the last character back */

    ctx->gpr[3] = s.value;
    for (u32 r = 20; r <= 31; r++) ctx->gpr[r] = save[r - 20];
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x40);
}

/* ======================================================================================================
 * modff with a static integer part
 * ====================================================================================================== */

static const u32 K_MODF_INT = SMALL_DATA_BELOW(0x3278);    /* f32: the integer part of the last call */
static const u32 K_ZERO_F = CONST_POOL_BELOW(0x2198);      /* f32 0.0 */
static const u32 K_I2F_BIAS = CONST_POOL_BELOW(0x2190);    /* f64 0x4330000080000000, the int-to-float bias */

/* modff stack frame (0x30 bytes, only partly used) */
enum { MODF_STK_X_COPY = 0x8, MODF_STK_X = 0xC, MODF_STK_FRAC = 0x10, MODF_STK_FCTIW = 0x18, MODF_STK_FCTIW_LO = 0x1C,
       MODF_STK_I2F_HI = 0x20, MODF_STK_I2F_LO = 0x24 };
/* IEEE single-precision pieces */
#define F32_EXP_MASK    0x7F800000u   /* exponent bits; all set = inf / NaN, all clear = zero / denormal */
#define F32_MANT_MASK   0x007FFFFFu   /* mantissa bits */
#define F32_EXP_2_24    0x4B800000    /* exponent bits of 2^24: from here on a float has no fraction */
#define I2F_HI_WORD     0x43300000u   /* high word of the f64 2^52 used for the int-to-float trick */
#define I2F_SIGN_FLIP   0x80000000u   /* xor turns the signed int into the biased low word */

/** modff(x) with the integer part kept in a static slot: returns the fraction of x (f1) and stores the integer part
 * (truncated toward zero) at 0x8057ECA8.  Zero and NaN: slot = x, x returned.  Infinity: slot = x, 0 returned.
 * Denormal: slot = 0, x returned.  |x| >= 2^24 or no fraction: slot = x, 0 returned.  r3 is left holding the exponent
 * bits of x (x & 0x7F800000).  Original 0x803845C8 (76 instr, a leaf with a 0x30-byte frame: the back chain and the
 * float spill words are written, r1 is not moved). */
void port_Vendor_modff_static(CPUState* ctx)
{
    const u32 sp = ctx->gpr[1] - 0x30;
    write_u32(ctx, sp, ctx->gpr[1]);                                   /* back chain */
    write_u32(ctx, sp + MODF_STK_X, f32_bits((f32)ctx->fpr[1]));
    write_u32(ctx, sp + MODF_STK_X_COPY, f32_bits((f32)ctx->fpr[1]));
    const u32 bits = read_u32(ctx, sp + MODF_STK_X_COPY);
    const u32 expo = bits & F32_EXP_MASK, mant = bits & F32_MANT_MASK;
    ctx->gpr[3] = expo;

    if (expo == F32_EXP_MASK ? mant != 0 : (expo == 0 && mant == 0)) {          /* NaN or zero */
        write_u32(ctx, K_MODF_INT, f32_bits((f32)ctx->fpr[1]));
        return;
    }
    if (expo == F32_EXP_MASK) {                                                 /* infinity */
        write_u32(ctx, K_MODF_INT, f32_bits((f32)ctx->fpr[1]));
        ctx->fpr[1] = (f64)f32_from(read_u32(ctx, K_ZERO_F)); ctx->ps1[1] = ctx->fpr[1];
        return;
    }
    if (expo == 0) {                                                           /* denormal */
        ctx->fpr[0] = (f64)f32_from(read_u32(ctx, K_ZERO_F)); ctx->ps1[0] = ctx->fpr[0];
        write_u32(ctx, K_MODF_INT, f32_bits((f32)ctx->fpr[0]));
        return;
    }

    /* normal number: i = (int)x, frac = x - (float)i */
    u64 fi;
    if (ppc_fctiw(ctx, ctx->fpr[1], true, &fi)) ctx->fpr[0] = f64_from(fi);
    mem_write64(ctx, sp + MODF_STK_FCTIW, f64_bits(ctx->fpr[0]));
    const u32 biased = read_u32(ctx, sp + MODF_STK_FCTIW_LO) ^ I2F_SIGN_FLIP;
    ctx->fpr[3] = f64_from(mem_read64(ctx, K_I2F_BIAS));
    write_u32(ctx, sp + MODF_STK_I2F_LO, biased);
    write_u32(ctx, sp + MODF_STK_I2F_HI, I2F_HI_WORD);
    ctx->fpr[0] = (f64)(f32)(f64_from(mem_read64(ctx, sp + MODF_STK_I2F_HI)) - ctx->fpr[3]); ctx->ps1[0] = ctx->fpr[0];
    ctx->fpr[2] = (f64)(f32)(ctx->fpr[1] - ctx->fpr[0]); ctx->ps1[2] = ctx->fpr[2];
    write_u32(ctx, sp + MODF_STK_FRAC, f32_bits((f32)ctx->fpr[2]));
    if (read_u32(ctx, sp + MODF_STK_FRAC) != 0) {
        ctx->gpr[3] = read_u32(ctx, sp + MODF_STK_X) & F32_EXP_MASK;
        if ((s32)ctx->gpr[3] < F32_EXP_2_24) {                                   /* |x| < 2^24: has a fraction */
            write_u32(ctx, sp + MODF_STK_I2F_LO, biased);
            write_u32(ctx, sp + MODF_STK_I2F_HI, I2F_HI_WORD);
            ctx->fpr[0] = (f64)(f32)(f64_from(mem_read64(ctx, sp + MODF_STK_I2F_HI)) - ctx->fpr[3]); ctx->ps1[0] = ctx->fpr[0];
            write_u32(ctx, K_MODF_INT, f32_bits((f32)ctx->fpr[0]));
            ctx->fpr[1] = ctx->fpr[2];                                         /* fmr: ps1 untouched */
            return;
        }
    }
    write_u32(ctx, K_MODF_INT, f32_bits((f32)ctx->fpr[1]));
    ctx->fpr[1] = (f64)f32_from(read_u32(ctx, K_ZERO_F)); ctx->ps1[1] = ctx->fpr[1];
}

/* ======================================================================================================
 * a clock in units of 64 time-base ticks
 * ====================================================================================================== */

static const u32 FN_OSGETTIME = SDK_OSGetTime;

/** Clock_Now() -> OSGetTime() >> 6 (the low 32 bits of the 64-bit time base divided by 64); r4 holds the same value.
 * Original 0x8038D970 (12 instr, 0x10-byte frame). */
void port_Clock64_Now(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    port_frame_enter(ctx, 0x10);
    const u32 hi = guest_call(ctx, FN_OSGETTIME, ctx->gpr[3]);
    const u32 lo = ctx->gpr[4];
    ctx->lr = 0x8038D980u;
    /* 64-bit time base shifted right by 6, low 32 bits kept */
    const u32 t = (lo >> 6) | (hi << 26);
    ctx->gpr[4] = t;
    ctx->gpr[3] = t;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x10);
}

/** Clock_Diff(a, b) -> b - a.  Original 0x8038D9A0 (2 instr). */
void port_Clock64_Diff(CPUState* ctx)
{
    ctx->gpr[3] = ctx->gpr[4] - ctx->gpr[3];
}

/** Clock_ToMicroseconds(units) -> units * 512 / 324 (64-tick units of the 40.5 MHz time base to microseconds),
 * computed as the original does: (units << 9) as 32 bits, times 0xCA4587E7, high word >> 8 (the shift wraps for
 * units >= 2^23).  Original 0x8038D9A8 (7 instr). */
void port_Clock64_ToMicroseconds(CPUState* ctx)
{
    /* units * 64 ticks, then * 8: with the 0xCA4587E7 / 2^40 factor this is ticks / 40.5 (ticks per microsecond) */
    const u32 x = (ctx->gpr[3] << 6) << 3;
    const u32 hi = (u32)(((u64)0xCA4587E7u * (u64)x) >> 32);
    ctx->gpr[0] = hi;
    ctx->gpr[3] = hi >> 8;
}

/* ======================================================================================================
 * ASK IME library
 * ====================================================================================================== */

/* the shared node pool's free list (nodes are linked through word 0) */
static const u32 G_IME_FREE_HEAD = SMALL_DATA_BELOW(0x3070);
static const u32 G_IME_FREE_COUNT = SMALL_DATA_BELOW(0x3074);

enum { NODE_LINK = 0x0, NODE_HANDLE = 0x4, NODE_NEXT = 0xC };
static const u32 FN_IME_RELEASE_HANDLE = 0x8039E1BCu;

/** Ime_FreeNodeChain(node) - walk a chain of nodes (next at +0xC): release each node's handle (+4) through 0x8039E1BC
 * unless it is -1 or equal to the previous node's handle, then push the node on the free list (head 0x8057EEB0, count
 * 0x8057EEAC).  r3 is left as the free count read last (before its increment), or 0 for an empty chain.
 * Original 0x8039C1E4 (38 instr, 0x18-byte frame, r30/r31 saved). */
void port_AskIme_FreeNodeChain(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x18);
    write_u32(ctx, sp + STK_SAVED_R31, s31);
    write_u32(ctx, sp + STK_SAVED_R30, s30);

    /* pop each node of the chain: release its handle once per run of equal handles, then push it on the free list */
    u32 node = ctx->gpr[3];
    u32 prev = 0xFFFFFFFFu;                       /* r4: the previous node's handle */
    ctx->gpr[4] = prev;
    while (node != 0) {
        const u32 next = read_u32(ctx, node + NODE_NEXT);
        if (prev == 0xFFFFFFFFu || read_u32(ctx, node + NODE_HANDLE) != prev) {
            const u32 h = read_u32(ctx, node + NODE_HANDLE);
            ctx->gpr[3] = h;
            if (h != 0xFFFFFFFFu) {
                ctx->gpr[30] = node; ctx->gpr[31] = next;
                ctx->gpr[3] = guest_call(ctx, FN_IME_RELEASE_HANDLE, h);
                ctx->lr = 0x8039C234u;
            }
        }
        prev = read_u32(ctx, node + NODE_HANDLE);
        ctx->gpr[4] = prev;
        write_u32(ctx, node + NODE_LINK, read_u32(ctx, G_IME_FREE_HEAD));
        const u32 count = read_u32(ctx, G_IME_FREE_COUNT);
        write_u32(ctx, G_IME_FREE_HEAD, node);
        write_u32(ctx, G_IME_FREE_COUNT, count + 1);
        ctx->gpr[3] = count;
        node = next;
    }
    /* an empty chain leaves r3 = the incoming 0 */

    ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x18);
}

/* an IME input context */
enum {
    IC_STATE = 0x00,       /* word, -1 = idle */
    IC_NODES = 0x04,       /* node chain (freed with Ime_FreeNodeChain), -1 = none */
    IC_LIST2 = 0x08,       /* node list freed by 0x8039C1AC, 0 / -1 = none */
    IC_LIST3 = 0x0C,       /* node list freed by 0x8039C174, 0 = none */
    IC_WORD10 = 0x10,
    IC_B14 = 0x14, IC_B15 = 0x15, IC_B16 = 0x16, IC_B17 = 0x17, IC_B18 = 0x18, IC_B19 = 0x19,
};
static const u32 FN_IME_FREE_CHAIN = 0x8039C1E4u;
static const u32 FN_IME_FREE_LIST2 = 0x8039C1ACu;
static const u32 FN_IME_FREE_LIST3 = 0x8039C174u;

/** Ime_ResetContext(ic, keep) - free the node lists of an input context and clear it.  keep == 0 also resets the state
 * (-1), frees the main node chain and clears its bytes 0x16..0x19; the second (+8) and third (+0xC) lists are freed and
 * cleared always.  r3 is left as 0x8039C174's result, or the 0 read from +0xC.  Original 0x8039A1F4 (44 instr,
 * 0x18-byte frame, r31 saved). */
void port_AskIme_ResetContext(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s31 = ctx->gpr[31];
    const u32 ic = ctx->gpr[3], keep = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x18);
    write_u32(ctx, sp + STK_SAVED_R31, s31);
    ctx->gpr[31] = ic;

    if (keep == 0) {
        write_u32(ctx, ic + IC_STATE, 0xFFFFFFFFu);
        write_u8(ctx, ic + IC_B18, 0xFF);
        const u32 nodes = read_u32(ctx, ic + IC_NODES);
        if (nodes != 0xFFFFFFFFu) {
            guest_call(ctx, FN_IME_FREE_CHAIN, nodes);
            ctx->lr = 0x8039A230u;
        }
        write_u32(ctx, ic + IC_NODES, 0);
        write_u8(ctx, ic + IC_B17, 0xFF);
        write_u8(ctx, ic + IC_B19, 0xFF);
        write_u8(ctx, ic + IC_B16, 0);
    }
    const u32 l2 = read_u32(ctx, ic + IC_LIST2);
    if (l2 != 0 && l2 != 0xFFFFFFFFu) {
        guest_call(ctx, FN_IME_FREE_LIST2, l2);
        ctx->lr = 0x8039A264u;
    }
    write_u32(ctx, ic + IC_LIST2, 0);
    u32 r3 = read_u32(ctx, ic + IC_LIST3);
    if (r3 != 0) {
        r3 = guest_call(ctx, FN_IME_FREE_LIST3, r3);
        ctx->lr = 0x8039A27Cu;
    }
    write_u32(ctx, ic + IC_LIST3, 0);
    write_u32(ctx, ic + IC_WORD10, 0);
    write_u8(ctx, ic + IC_B14, 0);
    write_u8(ctx, ic + IC_B15, 0);

    ctx->gpr[3] = r3;
    ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x18);
}

/* ======================================================================================================
 * AVE-TCP
 * ====================================================================================================== */

static const u32 G_AVE_STATE = SMALL_DATA_BELOW(0x2F7C);   /* s32: the stack's state (0 = not started, 1 = ..., 4 queries) */
static const u32 G_AVE_IFTAB = SMALL_DATA_BELOW(0x2F60);   /* pointer to the interface table */
static const u32 FN_AVE_STATE = 0x803A4408u;
static const u32 FN_AVE_GET_STATE = 0x803A43E4u;
static const u32 FN_AVE_803A441C = 0x803A441Cu;

/** AveTcp_State(s) -> the stack state: s < 4 (signed) stores it first, s >= 4 only reads.  Original 0x803A4408 (5 instr). */
void port_AveTcp_State(CPUState* ctx)
{
    const u32 s = ctx->gpr[3];
    if ((s32)s < 4) write_u32(ctx, G_AVE_STATE, s);
    ctx->gpr[3] = read_u32(ctx, G_AVE_STATE);
}

/** AveTcp_GetState() -> AveTcp_State(4), the current state.  Original 0x803A43E4 (9 instr, 8-byte frame). */
void port_AveTcp_GetState(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    port_frame_enter(ctx, 8);
    const u32 r = guest_call(ctx, FN_AVE_STATE, 4);
    ctx->lr = 0x803A43F8u;
    ctx->gpr[3] = r;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 8);
}

/* the interface table: s16 current index at +2, then per interface (0x28 bytes, from +0x28) an s16 entry index;
 * per entry (0x210 bytes, from the table base) an s16 kind at +0x206 and a byte at +0x2B0 */
enum { IF_CUR = 0x2, IF_STRIDE = 0x28, IF_ENTRY = 0x28, EN_STRIDE = 0x210, EN_KIND = 0x206, EN_BYTE = 0x2B0 };

/** AveTcp_GetLinkByte(out) -> 0 and *out = the byte at +0x2B0 of the current interface's entry, or an error:
 * -1 stack not started (state 0), -5 when 0x803A441C answers 0 and the state is 1, -3 when the current interface or its
 * entry index is outside 0..5 or the entry's kind (+0x206) is not 4.  Original 0x803A502C (52 instr, 0x18-byte frame,
 * r31 saved). */
void port_AveTcp_GetLinkByte(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s31 = ctx->gpr[31];
    const u32 out = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x18);
    write_u32(ctx, sp + STK_SAVED_R31, s31);
    ctx->gpr[31] = out;

    u32 ret;
    /* a state of 0 means the stack was never started */
    u32 r = guest_call(ctx, FN_AVE_GET_STATE, ctx->gpr[3]);
    ctx->lr = 0x803A5044u;
    if (r == 0) {
        ret = 0xFFFFFFFFu;
    } else {
        r = guest_call(ctx, FN_AVE_803A441C, ctx->gpr[3]);
        ctx->lr = 0x803A5058u;
        int gone = 0;
        if (r == 0) {
            r = guest_call(ctx, FN_AVE_GET_STATE, ctx->gpr[3]);
            ctx->lr = 0x803A5064u;
            gone = r == 1;
        }
        if (gone) {
            ret = (u32)-5;
        } else {
            /* look up the current interface, then its entry, and read the link byte of that entry */
            const u32 tab = read_u32(ctx, G_AVE_IFTAB);
            ctx->gpr[4] = tab;
            const s32 cur = rds16(ctx, tab + IF_CUR);
            if (cur < 0 || cur >= 6) {
                ret = (u32)-3;
            } else {
                const s32 ent = rds16(ctx, tab + (u32)cur * IF_STRIDE + IF_ENTRY);
                if (ent < 0 || ent >= 6) {
                    ret = (u32)-3;
                } else {
                    const u32 e = tab + (u32)ent * EN_STRIDE;
                    if (rds16(ctx, e + EN_KIND) != 4) {
                        ret = (u32)-3;
                    } else {
                        write_u8(ctx, out, read_u8(ctx, e + EN_BYTE));
                        ret = 0;
                    }
                }
            }
        }
    }

    ctx->gpr[3] = ret;
    ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x18);
}
