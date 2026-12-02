/* magnitude.c - the little expression language of ability magnitudes, e.g. "ap+d*2" or "hp/2" (see port.h for the rules of a port, layout.h for the offsets).
 *
 * FLOAT POLICY OF THE PORT: the two divisions go through single precision floats in the
 * original, so they do here, written the way the recompiler writes them - each step in double,
 * rounded to single where the instruction is a single one - and the conversion back to an
 * integer is the recompiler's own ppc_fctiw. */
#include <math.h>
#include "port.h"
#include "layout.h"

/* fsubs+fsubs+fdivs: both integers to single, the quotient to single */
static f64 divide(s32 a, s32 b) {
    return (f64)(f32)((f64)(f32)a / (f64)(f32)b);
}

/* PSO3_Float_Round: floor, as a single */
static f64 round_down(f64 x) {
    return (f64)(f32)floor(x);
}

/* PSO3_Float_AddAndRound: add the 0.5 the game keeps in its small data area, then floor */
static f64 round_half_up(CPUState* ctx, f64 x) {
    union { u32 bits; f32 value; } half = { g_u32(ctx, ctx->gpr[2] + SDA2_FLOAT_HALF) };
    return (f64)(f32)floor((f64)(f32)((f64)half.value + x));
}

/* fctiwz: to an integer, toward zero (out of range and NaN saturate, as on the console) */
static s32 to_int(CPUState* ctx, f64 x) {
    u64 result = 0;
    if (!ppc_fctiw(ctx, x, true, &result)) port_branch("Magnitude: float conversion refused");
    return (s32)(u32)result;
}

/* PSO3_Float_Round(f1) (original: 0x802450E8) */
void port_Float_Round(CPUState* ctx) {
    ctx->fpr[1] = round_down(ctx->fpr[1]);
    ctx->ps1[1] = ctx->fpr[1];
}

/* PSO3_Float_AddAndRound(f1) (original: 0x8024510C) */
void port_Float_AddAndRound(CPUState* ctx) {
    ctx->fpr[1] = round_half_up(ctx, ctx->fpr[1]);
    ctx->ps1[1] = ctx->fpr[1];
}

/* NextToken stack frame (0xA0 bytes): the word being read is copied to a scratch buffer here */
enum { NEXTTOKEN_STK_WORD = 8, NEXTTOKEN_WORD_MAX = 0x78 /* longest word the original buffer holds */ };

/* ParseMagnitude stack frame (0x50 bytes): the two out slots NextToken fills */
enum { PARSE_STK_OUT_VALUE = 8, PARSE_STK_OUT_KIND = 0xC };

/* guest strcmp-equal: 1 when both NUL-terminated strings match */
static int guest_streq(CPUState* ctx, u32 a, u32 b) {
    for (;; a++, b++) {
        if (g_u8(ctx, a) != g_u8(ctx, b)) return 0;
        if (!g_u8(ctx, a)) return 1;
    }
}

/* PSO3_MagnitudeExpr_NextToken(rules, text, out kind, out value) (original: 0x802494BC):
 * reads one token and returns the address after it, or 0 at the end of the text.
 *   kind 0  a space (nothing)            kind 4  +        kind 7  *
 *   kind 1  a variable, value = its number (the MAGVAR table: "ap", "hp", "d" ...)
 *   kind 2  a number, value = it         kind 3  -        kind 5  /   (rounds half up)
 *                                                         kind 6  //  (rounds down)
 * A word that is no variable gives kind 0 and value 0x27. Any other character is skipped and
 * leaves the caller's kind and value as they were (so after "+" it counts as a second "+"). */
void port_Magnitude_NextToken(CPUState* ctx) {
    u32 p = ctx->gpr[4];
    const u32 out_kind = ctx->gpr[5], out_value = ctx->gpr[6];
    const u32 f = port_frame_enter(ctx, 0xA0);
    const u32 word = f + NEXTTOKEN_STK_WORD;
    const u8 c = g_u8(ctx, p);
    u32 next;

    /* the first character decides the token kind */
    switch (c) {
    case 0:
        g_w32(ctx, out_kind, MAGTOK_NONE);
        port_frame_leave(ctx, 0xA0);
        ctx->gpr[3] = 0;
        return;
    case ' ': g_w32(ctx, out_kind, MAGTOK_NONE); break;
    case '+': g_w32(ctx, out_kind, MAGTOK_PLUS); break;
    case '-': g_w32(ctx, out_kind, MAGTOK_MINUS); break;
    case '*': g_w32(ctx, out_kind, MAGTOK_TIMES); break;
    case '/':
        if (g_u8(ctx, p + 1) == '/') {
            g_w32(ctx, out_kind, MAGTOK_DIV_DOWN);
            p++;
        } else {
            g_w32(ctx, out_kind, MAGTOK_DIV);
        }
        break;
    default:
        if (c >= '0' && c <= '9') {
            g_w32(ctx, out_kind, MAGTOK_NUMBER);
            g_w32(ctx, out_value, guest_call(ctx, PSO3_ParseDecimal, p));
            /* the original's test lets bytes of 0x80 and above count as digits here */
            while (g_u8(ctx, p + 1) >= '0' && g_s8(ctx, p + 1) <= '9') p++;
        } else if (c >= 'a' && c <= 'z') {
            u32 n = 0;
            for (; g_u8(ctx, p) >= 'a' && g_u8(ctx, p) <= 'z'; p++) {
                if (n < NEXTTOKEN_WORD_MAX) g_w8(ctx, word + n++, g_u8(ctx, p));
                else port_branch("NextToken: a word longer than the original's buffer");
            }
            g_w8(ctx, word + n, 0);
            g_w32(ctx, out_value, MAGVAR_COUNT);
            p--;
            g_w32(ctx, out_kind, MAGTOK_NONE);
            for (u32 i = 0; i < MAGVAR_COUNT; i++) {
                if (!guest_streq(ctx, word, g_u32(ctx, PSO3_MAGVAR_NAMES + i * 4))) continue;
                g_w32(ctx, out_value, i);
                g_w32(ctx, out_kind, MAGTOK_VARIABLE);
                break;
            }
        }
        break;
    }
    /* the next read starts one past the last character used */
    next = p + 1;
    port_frame_leave(ctx, 0xA0);
    ctx->gpr[3] = next;
}

static s32 apply_operator(CPUState* ctx, s32 op, s32 left, s32 right) {
    switch (op) {
    case MAGTOK_MINUS:    return (s32)((u32)left - (u32)right);
    case MAGTOK_PLUS:     return (s32)((u32)left + (u32)right);
    case MAGTOK_TIMES:    return (s32)((u32)left * (u32)right);
    case MAGTOK_DIV:      return to_int(ctx, round_half_up(ctx, divide(left, right)));
    case MAGTOK_DIV_DOWN: return to_int(ctx, round_down(divide(left, right)));
    default:              return right;     /* no operator yet: the value stands */
    }
}

/* PSO3_CardAbility_ParseMagnitude(rules, variables s32[0x27], text, condition context)
 * (original: 0x80249690): the value of a magnitude expression.
 *   - Strictly left to right, no precedence: "2+3*4" is 20.
 *   - A variable is read from the table PSO3_CardAbility_BuildVariables filled.
 *   - Using "d" or "dc" (the dice) marks the condition context (+3 = 1). */
void port_CardAbility_ParseMagnitude(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], vars = ctx->gpr[4], cond = ctx->gpr[6];
    u32 p = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x50);
    const u32 out_value = f + PARSE_STK_OUT_VALUE, out_kind = f + PARSE_STK_OUT_KIND;
    s32 value = 0, left = 0, op = 0;

    /* read tokens until the text ends; an operator folds the pending value into left */
    while ((p = guest_call(ctx, PSO3_MagnitudeExpr_NextToken, rules, p, out_kind, out_value)) != 0) {
        const s32 kind = g_s32(ctx, out_kind);
        if (kind == MAGTOK_NUMBER) {
            value = g_s32(ctx, out_value);
        } else if (kind == MAGTOK_VARIABLE) {
            const s32 v = g_s32(ctx, out_value);
            if (v < 0 || v >= MAGVAR_COUNT) continue;
            if (v == MAGVAR_D || v == MAGVAR_DC) g_w8(ctx, cond + COND_USED_DICE, 1);
            value = g_s32(ctx, vars + (u32)v * 4);
        } else if (kind >= MAGTOK_MINUS && kind <= MAGTOK_TIMES) {
            left = apply_operator(ctx, op, left, value);
            op = kind;
            value = 0;
        }
    }
    /* fold the last operand */
    value = apply_operator(ctx, op, left, value);
    port_frame_leave(ctx, 0x50);
    ctx->gpr[3] = (u32)value;
}
